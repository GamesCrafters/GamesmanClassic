/************************************************************************
**
** NAME:        monitama.c
**
** DESCRIPTION: Onitama
**
** AUTHOR:      GamesCrafters (ported from GamesmanPy's onitama.py)
**
** DATE:        2026-12-01
**
** RULES (identical to GamesmanPy/games/src/games/onitama.py):
**   - Red (lowercase p/m) starts on the bottom row and moves first,
**     Blue (uppercase P/M) starts on the top row. Each side has one
**     master (m/M) in column COLS/2 and pawns on the rest of its row.
**   - Five cards: horse, goose, elephant, mantis, rat. Red holds two,
**     Blue holds two, and one is "queued" for the player to move.
**   - On a turn the mover picks a card in hand and moves one of their
**     pieces by one of that card's offsets (Blue's offsets are rotated
**     180 degrees). A piece may land on an empty square or capture an
**     opposing piece. The used card is queued for the opponent and the
**     mover picks up the card that was queued for them.
**   - If no piece can move, the mover just plays a card (a pass).
**   - You lose if your master is captured or if the opposing master
**     reaches your master's starting square (its "temple").
**
** VARIANTS (option ids):
**   1: 3x4            (3 columns x 4 rows, regular cards)
**   2: 3x4_balanced   (3 columns x 4 rows, balanced cards)
**   3: 4x4            (4 columns x 4 rows, regular cards)
**   4: 4x4_balanced   (4 columns x 4 rows, balanced cards)
**
** HASHING / TIERS:
**   A tier is (kind, red pawns, blue pawns). kind 0 = both masters on
**   the board; kind 1 = red master captured (red to move, lost);
**   kind 2 = blue master captured (blue to move, lost). Pieces are
**   never added, so captures only move to child tiers and the tier
**   graph is acyclic apart from self-loops.
**
**   Within a tier a position is ranked as
**     (board rank * 30 + card state) * 2 + turn     (kind 0)
**      board rank * 30 + card state                  (kinds 1 and 2)
**   where card state enumerates the 30 ways to deal the five cards
**   into red hand (2), blue hand (2), and the queue (1).
**
**   Most of the hash space is unreachable from the start position, so
**   when solving, IsLegal() restricts the solver to the positions
**   reachable from the start (computed once with a bitset BFS). This
**   keeps the solver's frontier lists small enough to solve 4x4.
**
** STRINGS:
**   Position: "<turn>_<board><6 card slots>" (same as GamesmanPy's
**   AutoGUI string). turn is 1 (red) or 2 (blue). The board is
**   row-major from the top (Blue's side), '-' for empty. The card slots
**   are: blue hand (sorted by name), blue queued card, red hand
**   (sorted by name), red queued card. Only the mover has a queued card;
**   the other queue slot holds the turn arrow, 'd' (pointing down at red)
**   on red's turn or 'u' (pointing up at blue) on blue's turn ('-' is
**   also accepted as empty when parsing). Blue's cards are uppercase. Card characters: h=horse g=goose e=elephant n=mantis
**   r=rat.
**
************************************************************************/

#include "gamesman.h"

/* IMPORTANT GLOBAL VARIABLES */
CONST_STRING kAuthorName = "GamesCrafters";
CONST_STRING kGameName = "Onitama";
CONST_STRING kDBName = "onitama";
POSITION gNumberOfPositions = 0;
POSITION gInitialPosition = 0;
BOOLEAN kPartizan = TRUE;
BOOLEAN kTieIsPossible = FALSE;
BOOLEAN kLoopy = TRUE;
BOOLEAN kSupportsSymmetries = FALSE;
POSITION kBadPosition = -1;
BOOLEAN kDebugDetermineValue = FALSE;
BOOLEAN kGameSpecificMenu = TRUE;
BOOLEAN kDebugMenu = FALSE;

CONST_STRING kHelpGraphicInterface = "";
CONST_STRING kHelpTextInterface =
    "Type a move as <card letter><from square><to square>, e.g. 'ha1a2'\n"
    "moves the piece on a1 to a2 using the horse card. Card letters:\n"
    "h=horse, g=goose, e=elephant, m=mantis, r=rat. If no piece can\n"
    "move, type just the card letter to play that card.";
CONST_STRING kHelpOnYourTurn =
    "Pick a card in your hand and move one of your pieces by one of\n"
    "that card's offsets. The card then goes to your opponent.";
CONST_STRING kHelpStandardObjective =
    "Capture the opposing master, or move your master onto the opposing\n"
    "master's starting square.";
CONST_STRING kHelpReverseObjective = "";
CONST_STRING kHelpTieOccursWhen = "";
CONST_STRING kHelpExample = "";

void *gGameSpecificTclInit = NULL;
void SetTclCGameSpecificOptions(int theOptions[]) { (void)theOptions; }
void DebugMenu(void) {}

/* Tier and undo-move API */
TIERLIST *getTierChildren(TIER tier);
TIERPOSITION numberOfTierPositions(TIER tier);
STRING tierToString(TIER tier);
UNDOMOVELIST *GenerateUndoMovesToTier(POSITION position, TIER tier);
POSITION UndoMove(POSITION position, UNDOMOVE undoMove);
BOOLEAN IsLegal(POSITION position);

/*********** GAME DEFINITION ***********/

#define NUM_CARDS 5
#define MAX_CARD_MOVES 4
#define MAX_SQUARES 16
#define NUM_CARD_STATES 30

#define RED 0
#define BLUE 1
#define QUEUE 2 /* owner value for the card queued for the player to move */

#define KIND_NORMAL 0
#define KIND_RED_DEAD 1
#define KIND_BLUE_DEAD 2

enum { HORSE, GOOSE, ELEPHANT, MANTIS, RAT };

static const char *kCardNames[NUM_CARDS] = {"horse", "goose", "elephant", "mantis", "rat"};
/* AutoGUI card characters (GamesmanPy's autogui_card_chars) */
static const char kCardAutoGUIChars[NUM_CARDS] = {'h', 'g', 'e', 'n', 'r'};
/* Text UI card letters (first letter of the name, like GamesmanPy's move repr) */
static const char kCardTextChars[NUM_CARDS] = {'h', 'g', 'e', 'm', 'r'};
/* Rank of each card name in alphabetical order, used to sort hands */
static const int kCardAlphaRank[NUM_CARDS] = {2, 1, 0, 3, 4};

typedef struct {
    int numMoves;
    int moves[MAX_CARD_MOVES][2]; /* (dx, dy) from Red's point of view */
} Card;

static const Card kRegularCards[NUM_CARDS] = {
    {3, {{0, 1}, {-1, 0}, {0, -1}}},          /* horse */
    {4, {{-1, 0}, {1, 0}, {-1, 1}, {1, -1}}}, /* goose */
    {4, {{-1, 0}, {1, 0}, {-1, 1}, {1, 1}}},  /* elephant */
    {3, {{0, -1}, {-1, 1}, {1, 1}}},          /* mantis */
    {3, {{0, 1}, {-1, 0}, {1, 1}}},           /* rat */
};

static const Card kBalancedCards[NUM_CARDS] = {
    {1, {{0, 2}}},                   /* horse */
    {2, {{0, 1}, {1, -1}}},          /* goose */
    {2, {{-1, 0}, {1, 0}}},          /* elephant */
    {3, {{0, -1}, {-1, 1}, {1, 1}}}, /* mantis */
    {2, {{0, 1}, {-1, 0}}},          /* rat */
};

/* Variant state */
static int gVariant = 3;
static int ROWS = 4, COLS = 4, NSQ = 16, NPAWNS = 3, NT = 16;
static const Card *gCards = kRegularCards;

typedef struct {
    char board[MAX_SQUARES]; /* '-', 'p', 'm', 'P', 'M' */
    int turn;                /* RED or BLUE */
    int owner[NUM_CARDS];    /* RED, BLUE, or QUEUE */
} OPos;

/* Combinatorics and card state tables */
static POSITION C[MAX_SQUARES + 1][MAX_SQUARES + 1];
static int gCardStates[NUM_CARD_STATES][NUM_CARDS];
static int gCardStateIndex[243]; /* base-3 owner code -> card state, or -1 */

/* Global (window-independent) index of every tier, used for reachability */
#define MAX_TIERS 48
static POSITION gTierOffset[MAX_TIERS + 1];

static void InitTables(void) {
    for (int n = 0; n <= MAX_SQUARES; n++) {
        for (int k = 0; k <= MAX_SQUARES; k++) {
            if (k > n) C[n][k] = 0;
            else if (k == 0 || k == n) C[n][k] = 1;
            else C[n][k] = C[n - 1][k - 1] + C[n - 1][k];
        }
    }
    int count = 0;
    for (int code = 0; code < 243; code++) {
        int owners[NUM_CARDS], tally[3] = {0, 0, 0}, c = code;
        for (int i = 0; i < NUM_CARDS; i++) {
            owners[i] = c % 3;
            c /= 3;
            tally[owners[i]]++;
        }
        if (tally[RED] == 2 && tally[BLUE] == 2 && tally[QUEUE] == 1) {
            memcpy(gCardStates[count], owners, sizeof(owners));
            gCardStateIndex[code] = count++;
        } else {
            gCardStateIndex[code] = -1;
        }
    }
}

static int CardStateOf(const int owner[NUM_CARDS]) {
    int code = 0;
    for (int i = NUM_CARDS - 1; i >= 0; i--) code = code * 3 + owner[i];
    return gCardStateIndex[code];
}

/*********** TIER LAYOUT ***********/

static TIER MakeTier(int kind, int r, int b) { return (TIER)(kind * NT + r * (NPAWNS + 1) + b); }

static void SplitTier(TIER tier, int *kind, int *r, int *b) {
    *kind = (int)(tier / NT);
    int rest = (int)(tier % NT);
    *r = rest / (NPAWNS + 1);
    *b = rest % (NPAWNS + 1);
}

static POSITION BoardCount(int kind, int r, int b) {
    if (kind == KIND_NORMAL)
        return (POSITION)NSQ * (NSQ - 1) * C[NSQ - 2][r] * C[NSQ - 2 - r][b];
    return (POSITION)NSQ * C[NSQ - 1][r] * C[NSQ - 1 - r][b];
}

static TIERPOSITION TierSize(TIER tier) {
    int kind, r, b;
    SplitTier(tier, &kind, &r, &b);
    return BoardCount(kind, r, b) * NUM_CARD_STATES * (kind == KIND_NORMAL ? 2 : 1);
}

static int NumTiers(void) { return 3 * NT; }

/*********** BOARD RANKING ***********/

/* Rank of a k-subset given as ascending indices (combinatorial number system). */
static POSITION RankSubset(const int *idx, int k) {
    POSITION rank = 0;
    for (int i = 0; i < k; i++) rank += C[idx[i]][i + 1];
    return rank;
}

static void UnrankSubset(POSITION rank, int k, int *idx) {
    for (int i = k; i >= 1; i--) {
        int x = i - 1;
        while (C[x + 1][i] <= rank) x++;
        idx[i - 1] = x;
        rank -= C[x][i];
    }
}

static void RemoveAt(int *avail, int *n, int j) {
    for (int t = j; t < *n - 1; t++) avail[t] = avail[t + 1];
    (*n)--;
}

/* Board rank: masters first (m then M, whichever are present), then the
   red pawn subset, then the blue pawn subset, each over the squares not
   yet used. */
static POSITION RankBoard(const char *board, int kind, int r, int b) {
    int avail[MAX_SQUARES], n = NSQ;
    for (int i = 0; i < NSQ; i++) avail[i] = i;
    POSITION rank = 0;
    char masters[2];
    int numMasters = 0;
    if (kind != KIND_RED_DEAD) masters[numMasters++] = 'm';
    if (kind != KIND_BLUE_DEAD) masters[numMasters++] = 'M';
    for (int t = 0; t < numMasters; t++) {
        int j = 0;
        while (board[avail[j]] != masters[t]) j++;
        rank = rank * n + j;
        RemoveAt(avail, &n, j);
    }
    const char pawns[2] = {'p', 'P'};
    const int counts[2] = {r, b};
    for (int t = 0; t < 2; t++) {
        int idx[MAX_SQUARES], k = 0;
        for (int j = 0; j < n; j++)
            if (board[avail[j]] == pawns[t]) idx[k++] = j;
        rank = rank * C[n][counts[t]] + RankSubset(idx, k);
        for (int j = k - 1; j >= 0; j--) RemoveAt(avail, &n, idx[j]);
    }
    return rank;
}

static void UnrankBoard(POSITION rank, int kind, int r, int b, char *board) {
    int numMasters = (kind == KIND_NORMAL) ? 2 : 1;
    char masters[2];
    int m = 0;
    if (kind != KIND_RED_DEAD) masters[m++] = 'm';
    if (kind != KIND_BLUE_DEAD) masters[m++] = 'M';

    /* Mixed-radix digits, decoded from the last one. */
    POSITION radix[4];
    int nd = 0, n = NSQ;
    for (int t = 0; t < numMasters; t++) radix[nd++] = n--;
    radix[nd++] = C[n][r];
    n -= r;
    radix[nd++] = C[n][b];
    POSITION digit[4];
    for (int t = nd - 1; t >= 0; t--) {
        digit[t] = rank % radix[t];
        rank /= radix[t];
    }

    int avail[MAX_SQUARES];
    n = NSQ;
    for (int i = 0; i < NSQ; i++) {
        avail[i] = i;
        board[i] = '-';
    }
    for (int t = 0; t < numMasters; t++) {
        int j = (int)digit[t];
        board[avail[j]] = masters[t];
        RemoveAt(avail, &n, j);
    }
    const char pawns[2] = {'p', 'P'};
    const int counts[2] = {r, b};
    for (int t = 0; t < 2; t++) {
        int idx[MAX_SQUARES];
        UnrankSubset(digit[numMasters + t], counts[t], idx);
        for (int j = 0; j < counts[t]; j++) board[avail[idx[j]]] = pawns[t];
        for (int j = counts[t] - 1; j >= 0; j--) RemoveAt(avail, &n, idx[j]);
    }
}

/*********** POSITION <-> (TIER, TIERPOSITION) ***********/

static void PosToTier(const OPos *p, TIER *tier, TIERPOSITION *tierpos) {
    int r = 0, b = 0, hasm = 0, hasM = 0;
    for (int i = 0; i < NSQ; i++) {
        switch (p->board[i]) {
            case 'p': r++; break;
            case 'P': b++; break;
            case 'm': hasm = 1; break;
            case 'M': hasM = 1; break;
        }
    }
    int kind = !hasm ? KIND_RED_DEAD : (!hasM ? KIND_BLUE_DEAD : KIND_NORMAL);
    POSITION boardRank = RankBoard(p->board, kind, r, b);
    POSITION cs = (POSITION)CardStateOf(p->owner);
    *tier = MakeTier(kind, r, b);
    *tierpos = boardRank * NUM_CARD_STATES + cs;
    if (kind == KIND_NORMAL) *tierpos = *tierpos * 2 + p->turn;
}

static void TierToPos(TIER tier, TIERPOSITION tierpos, OPos *p) {
    int kind, r, b;
    SplitTier(tier, &kind, &r, &b);
    if (kind == KIND_NORMAL) {
        p->turn = (int)(tierpos & 1);
        tierpos >>= 1;
    } else {
        /* the side whose master was captured is the side to move */
        p->turn = (kind == KIND_RED_DEAD) ? RED : BLUE;
    }
    memcpy(p->owner, gCardStates[tierpos % NUM_CARD_STATES], sizeof(p->owner));
    UnrankBoard(tierpos / NUM_CARD_STATES, kind, r, b, p->board);
}

static POSITION Hash(const OPos *p) {
    TIER tier;
    TIERPOSITION tierpos;
    PosToTier(p, &tier, &tierpos);
    return gHashToWindowPosition(tierpos, tier);
}

static void Unhash(POSITION position, OPos *p) {
    TIER tier;
    TIERPOSITION tierpos;
    gUnhashToTierPosition(position, &tierpos, &tier);
    TierToPos(tier, tierpos, p);
}

/*********** RULES (window independent) ***********/

static BOOLEAN IsOwnPiece(char piece, int player) {
    return player == RED ? (piece == 'p' || piece == 'm') : (piece == 'P' || piece == 'M');
}

/* Where a mover's piece at (row, col) lands using offset (dx, dy).
   Returns -1 if off the board. */
static int Target(int player, int square, int dx, int dy) {
    int row = square / COLS, col = square % COLS;
    int nr = (player == RED) ? row - dy : row + dy;
    int nc = (player == RED) ? col + dx : col - dx;
    if (nr < 0 || nr >= ROWS || nc < 0 || nc >= COLS) return -1;
    return nr * COLS + nc;
}

/* Inverse of Target: the square a piece came from to land on `square`. */
static int Source(int player, int square, int dx, int dy) {
    int row = square / COLS, col = square % COLS;
    int sr = (player == RED) ? row + dy : row - dy;
    int sc = (player == RED) ? col - dx : col + dx;
    if (sr < 0 || sr >= ROWS || sc < 0 || sc >= COLS) return -1;
    return sr * COLS + sc;
}

static int QueuedCard(const OPos *p) {
    for (int c = 0; c < NUM_CARDS; c++)
        if (p->owner[c] == QUEUE) return c;
    return -1;
}

/* Moves are (card << 10) | (from << 5) | to; from == to means a pass. */
#define MAKE_MOVE(card, from, to) (((card) << 10) | ((from) << 5) | (to))
#define MOVE_CARD(m) (((m) >> 10) & 0x7)
#define MOVE_FROM(m) (((m) >> 5) & 0x1f)
#define MOVE_TO(m) ((m) & 0x1f)

static int PieceMoves(const OPos *p, MOVE *out) {
    int n = 0;
    for (int c = 0; c < NUM_CARDS; c++) {
        if (p->owner[c] != p->turn) continue;
        for (int k = 0; k < gCards[c].numMoves; k++) {
            for (int sq = 0; sq < NSQ; sq++) {
                if (!IsOwnPiece(p->board[sq], p->turn)) continue;
                int to = Target(p->turn, sq, gCards[c].moves[k][0], gCards[c].moves[k][1]);
                if (to >= 0 && !IsOwnPiece(p->board[to], p->turn))
                    out[n++] = MAKE_MOVE(c, sq, to);
            }
        }
    }
    return n;
}

static int AllMoves(const OPos *p, MOVE *out) {
    int n = PieceMoves(p, out);
    if (n == 0) {
        for (int c = 0; c < NUM_CARDS; c++)
            if (p->owner[c] == p->turn) out[n++] = MAKE_MOVE(c, 0, 0);
    }
    return n;
}

static void ApplyMove(OPos *p, MOVE move) {
    int card = MOVE_CARD(move), from = MOVE_FROM(move), to = MOVE_TO(move);
    if (from != to) {
        p->board[to] = p->board[from];
        p->board[from] = '-';
    }
    int queued = QueuedCard(p);
    p->owner[queued] = p->turn;
    p->owner[card] = QUEUE;
    p->turn ^= 1;
}

static VALUE PrimitiveOf(const OPos *p) {
    int hasm = 0, hasM = 0, mInTemple = 0, MInTemple = 0;
    int redTemple = COLS / 2, blueTemple = (ROWS - 1) * COLS + COLS / 2;
    for (int i = 0; i < NSQ; i++) {
        if (p->board[i] == 'm') {
            hasm = 1;
            if (i == redTemple) mInTemple = 1;
        } else if (p->board[i] == 'M') {
            hasM = 1;
            if (i == blueTemple) MInTemple = 1;
        }
    }
    if (p->turn == RED) {
        if (MInTemple || !hasm) return lose;
        if (!hasM || mInTemple) return win;
    } else {
        if (!hasM || mInTemple) return lose;
        if (MInTemple || !hasm) return win;
    }
    return undecided;
}

static void StartPos(OPos *p) {
    for (int i = 0; i < NSQ; i++) p->board[i] = '-';
    for (int col = 0; col < COLS; col++) {
        p->board[col] = (col == COLS / 2) ? 'M' : 'P';
        p->board[(ROWS - 1) * COLS + col] = (col == COLS / 2) ? 'm' : 'p';
    }
    p->owner[HORSE] = RED;
    p->owner[GOOSE] = RED;
    p->owner[MANTIS] = BLUE;
    p->owner[RAT] = BLUE;
    p->owner[ELEPHANT] = QUEUE; /* elephant is a red card, so red moves first */
    p->turn = RED;
}

/*********** VARIANTS ***********/

static void ApplyVariant(void) {
    COLS = (gVariant <= 2) ? 3 : 4;
    ROWS = 4;
    NSQ = ROWS * COLS;
    NPAWNS = COLS - 1;
    NT = (NPAWNS + 1) * (NPAWNS + 1);
    gCards = (gVariant % 2 == 1) ? kRegularCards : kBalancedCards;

    gTierOffset[0] = 0;
    for (int t = 0; t < NumTiers(); t++) gTierOffset[t + 1] = gTierOffset[t] + TierSize(t);
    gNumberOfPositions = gTierOffset[NumTiers()];

    OPos start;
    StartPos(&start);
    TIER tier;
    TIERPOSITION tierpos;
    PosToTier(&start, &tier, &tierpos);
    gInitialTier = tier;
    gInitialTierPosition = tierpos;
    gInitialPosition = tierpos;
}

/*********** REACHABILITY (used by IsLegal while solving) ***********/

static unsigned long long *gReach = NULL;

#define BIT_GET(a, i) (((a)[(i) >> 6] >> ((i) & 63)) & 1ULL)
#define BIT_SET(a, i) ((a)[(i) >> 6] |= 1ULL << ((i) & 63))

static POSITION GlobalIndex(const OPos *p) {
    TIER tier;
    TIERPOSITION tierpos;
    PosToTier(p, &tier, &tierpos);
    return gTierOffset[tier] + tierpos;
}

static void GlobalToPos(POSITION g, OPos *p) {
    TIER t = 0;
    while (gTierOffset[t + 1] <= g) t++;
    TierToPos(t, g - gTierOffset[t], p);
}

static void ReachFileName(char *buf, size_t size) {
    snprintf(buf, size, "data/m%s_%d_reach.bin", kDBName, gVariant);
}

/* Breadth-first search over all positions reachable from the start,
   using bitsets for the visited set and the frontiers. The result is
   cached in data/ so a restarted solve doesn't redo it. */
static void ComputeReachable(void) {
    POSITION total = gTierOffset[NumTiers()];
    size_t words = (size_t)(total / 64 + 1);
    char fileName[256];
    ReachFileName(fileName, sizeof(fileName));

    gReach = (unsigned long long *)calloc(words, sizeof(unsigned long long));
    if (gReach == NULL) {
        fprintf(stderr, "Onitama: could not allocate reachability bitset\n");
        ExitStageRight();
    }
    FILE *f = fopen(fileName, "rb");
    if (f != NULL) {
        size_t got = fread(gReach, sizeof(unsigned long long), words, f);
        fclose(f);
        if (got == words) {
            printf("Onitama: loaded reachable positions from %s\n", fileName);
            return;
        }
        memset(gReach, 0, words * sizeof(unsigned long long));
    }

    printf("Onitama: computing reachable positions (%llu hashed)...\n", total);
    unsigned long long *frontier = (unsigned long long *)calloc(words, sizeof(unsigned long long));
    unsigned long long *next = (unsigned long long *)calloc(words, sizeof(unsigned long long));
    if (frontier == NULL || next == NULL) {
        fprintf(stderr, "Onitama: could not allocate BFS frontier bitsets\n");
        ExitStageRight();
    }
    OPos start;
    StartPos(&start);
    POSITION s = GlobalIndex(&start);
    BIT_SET(gReach, s);
    BIT_SET(frontier, s);

    POSITION reached = 1, frontierSize = 1;
    int depth = 0;
    MOVE moves[64];
    while (frontierSize > 0) {
        frontierSize = 0;
        for (size_t w = 0; w < words; w++) {
            unsigned long long bits = frontier[w];
            while (bits) {
                int bit = __builtin_ctzll(bits);
                bits &= bits - 1;
                OPos p;
                GlobalToPos((POSITION)w * 64 + bit, &p);
                if (PrimitiveOf(&p) != undecided) continue;
                int n = AllMoves(&p, moves);
                for (int i = 0; i < n; i++) {
                    OPos child = p;
                    ApplyMove(&child, moves[i]);
                    POSITION g = GlobalIndex(&child);
                    if (!BIT_GET(gReach, g)) {
                        BIT_SET(gReach, g);
                        BIT_SET(next, g);
                        frontierSize++;
                    }
                }
            }
        }
        reached += frontierSize;
        depth++;
        unsigned long long *tmp = frontier;
        frontier = next;
        next = tmp;
        memset(next, 0, words * sizeof(unsigned long long));
    }
    free(frontier);
    free(next);

    printf("Onitama: %llu reachable positions (%.2f%% of hash), BFS depth %d\n",
           reached, 100.0 * reached / total, depth);
    for (int t = 0; t < NumTiers(); t++) {
        POSITION cnt = 0;
        for (POSITION g = gTierOffset[t]; g < gTierOffset[t + 1]; g++) cnt += BIT_GET(gReach, g);
        if (cnt > 0) {
            STRING name = tierToString(t);
            printf("  tier %2d (%s): %llu of %llu\n", t, name, cnt, gTierOffset[t + 1] - gTierOffset[t]);
            SafeFree(name);
        }
    }

    f = fopen(fileName, "wb");
    if (f != NULL) {
        fwrite(gReach, sizeof(unsigned long long), words, f);
        fclose(f);
    }
}

BOOLEAN IsLegal(POSITION position) {
    if (gReach == NULL) ComputeReachable();
    TIER tier;
    TIERPOSITION tierpos;
    gUnhashToTierPosition(position, &tierpos, &tier);
    return (BOOLEAN)BIT_GET(gReach, gTierOffset[tier] + tierpos);
}

/*********** GAMESMAN SOLVING API ***********/

void InitializeGame(void) {
    if (gIsInteract) {
        gLoadTierdbArray = FALSE;
    }
    InitTables();
    ApplyVariant();

    kSupportsTierGamesman = TRUE;
    kExclusivelyTierGamesman = TRUE;
    gTierChildrenFunPtr = &getTierChildren;
    gNumberOfTierPositionsFunPtr = &numberOfTierPositions;
    gTierToStringFunPtr = &tierToString;
    gUnDoMoveFunPtr = &UndoMove;
    gGenerateUndoMovesToTierFunPtr = &GenerateUndoMovesToTier;
    gIsLegalFunPtr = &IsLegal;
}

MOVELIST *GenerateMoves(POSITION position) {
    OPos p;
    Unhash(position, &p);
    MOVELIST *list = NULL;
    if (PrimitiveOf(&p) != undecided) return NULL;
    MOVE moves[64];
    int n = AllMoves(&p, moves);
    for (int i = n - 1; i >= 0; i--) list = CreateMovelistNode(moves[i], list);
    return list;
}

POSITION DoMove(POSITION position, MOVE move) {
    OPos p;
    Unhash(position, &p);
    ApplyMove(&p, move);
    return Hash(&p);
}

VALUE Primitive(POSITION position) {
    OPos p;
    Unhash(position, &p);
    return PrimitiveOf(&p);
}

POSITION GetCanonicalPosition(POSITION position) { return position; }

/*********** TIER / UNDOMOVE API ***********/

TIERLIST *getTierChildren(TIER tier) {
    int kind, r, b;
    SplitTier(tier, &kind, &r, &b);
    if (kind != KIND_NORMAL) return NULL; /* every position is a primitive loss */
    TIERLIST *list = NULL;
    list = CreateTierlistNode(MakeTier(KIND_BLUE_DEAD, r, b), list);
    list = CreateTierlistNode(MakeTier(KIND_RED_DEAD, r, b), list);
    if (b > 0) list = CreateTierlistNode(MakeTier(KIND_NORMAL, r, b - 1), list);
    if (r > 0) list = CreateTierlistNode(MakeTier(KIND_NORMAL, r - 1, b), list);
    list = CreateTierlistNode(tier, list);
    return list;
}

TIERPOSITION numberOfTierPositions(TIER tier) { return TierSize(tier); }

STRING tierToString(TIER tier) {
    int kind, r, b;
    SplitTier(tier, &kind, &r, &b);
    STRING s = (STRING)SafeMalloc(64);
    const char *what = kind == KIND_NORMAL ? "" : (kind == KIND_RED_DEAD ? ", red master captured" : ", blue master captured");
    snprintf(s, 64, "%d red pawns, %d blue pawns%s", r, b, what);
    return s;
}

/* Undo moves are (restored piece << 15) | (card the parent had queued << 10)
   | (from << 5) | to, where restored piece is 0 for none or 1-4 for p, P, m,
   M captured on `to`; from == to means the parent passed. */
static const char kRestoreChars[5] = {'-', 'p', 'P', 'm', 'M'};
#define MAKE_UNDO(restore, q, from, to) (((restore) << 15) | ((q) << 10) | ((from) << 5) | (to))

static void BuildParent(const OPos *child, UNDOMOVE undo, OPos *parent) {
    int restore = (undo >> 15) & 0x7, q = (undo >> 10) & 0x7;
    int from = (undo >> 5) & 0x1f, to = undo & 0x1f;
    *parent = *child;
    int mover = child->turn ^ 1;
    int used = QueuedCard(child);
    parent->turn = mover;
    parent->owner[used] = mover;
    parent->owner[q] = QUEUE;
    if (from != to) {
        parent->board[from] = child->board[to];
        parent->board[to] = kRestoreChars[restore];
    }
}

UNDOMOVELIST *GenerateUndoMovesToTier(POSITION position, TIER tier) {
    OPos child;
    TIER childTier;
    TIERPOSITION childTierPos;
    gUnhashToTierPosition(position, &childTierPos, &childTier);
    TierToPos(childTier, childTierPos, &child);

    int mover = child.turn ^ 1; /* the player who made the move into `child` */
    int pk, pr, pb, ck, cr, cb;
    SplitTier(tier, &pk, &pr, &pb);
    SplitTier(childTier, &ck, &cr, &cb);
    if (pk != KIND_NORMAL) return NULL;

    /* Which piece, if any, the mover captured to get from `tier` to `childTier`. */
    int restore;
    if (tier == childTier) restore = 0;
    else if (ck == KIND_NORMAL && cr == pr - 1 && cb == pb && mover == BLUE) restore = 1;
    else if (ck == KIND_NORMAL && cr == pr && cb == pb - 1 && mover == RED) restore = 2;
    else if (ck == KIND_RED_DEAD && cr == pr && cb == pb && mover == BLUE) restore = 3;
    else if (ck == KIND_BLUE_DEAD && cr == pr && cb == pb && mover == RED) restore = 4;
    else return NULL;

    int used = QueuedCard(&child);
    UNDOMOVELIST *list = NULL;
    for (int q = 0; q < NUM_CARDS; q++) {
        if (child.owner[q] != mover) continue;
        for (int k = 0; k < gCards[used].numMoves; k++) {
            int dx = gCards[used].moves[k][0], dy = gCards[used].moves[k][1];
            for (int to = 0; to < NSQ; to++) {
                if (!IsOwnPiece(child.board[to], mover)) continue;
                int from = Source(mover, to, dx, dy);
                if (from < 0 || child.board[from] != '-') continue;
                UNDOMOVE undo = MAKE_UNDO(restore, q, from, to);
                OPos parent;
                BuildParent(&child, undo, &parent);
                if (PrimitiveOf(&parent) == undecided)
                    list = CreateUndoMovelistNode(undo, list);
            }
        }
        if (restore == 0) {
            /* The parent passed: same board, and it had no piece moves. */
            UNDOMOVE undo = MAKE_UNDO(0, q, 0, 0);
            OPos parent;
            BuildParent(&child, undo, &parent);
            MOVE moves[64];
            if (PrimitiveOf(&parent) == undecided && PieceMoves(&parent, moves) == 0)
                list = CreateUndoMovelistNode(undo, list);
        }
    }
    return list;
}

POSITION UndoMove(POSITION position, UNDOMOVE undoMove) {
    OPos child, parent;
    Unhash(position, &child);
    BuildParent(&child, undoMove, &parent);
    return Hash(&parent);
}

/*********** STRINGS ***********/

static void SortedHand(const OPos *p, int player, int hand[2]) {
    int n = 0;
    for (int c = 0; c < NUM_CARDS; c++)
        if (p->owner[c] == player) hand[n++] = c;
    if (kCardAlphaRank[hand[0]] > kCardAlphaRank[hand[1]]) {
        int t = hand[0];
        hand[0] = hand[1];
        hand[1] = t;
    }
}

static void PosToString(const OPos *p, char *buf) {
    char body[MAX_SQUARES + 7];
    memcpy(body, p->board, NSQ);
    int k = NSQ;
    for (int side = 0; side < 2; side++) {
        int player = side == 0 ? BLUE : RED;
        int hand[2];
        SortedHand(p, player, hand);
        for (int i = 0; i < 2; i++) {
            char ch = kCardAutoGUIChars[hand[i]];
            body[k++] = player == BLUE ? (char)(ch - 'a' + 'A') : ch;
        }
        if (p->turn == player) {
            char ch = kCardAutoGUIChars[QueuedCard(p)];
            body[k++] = player == BLUE ? (char)(ch - 'a' + 'A') : ch;
        } else {
            /* The non-mover's queue slot is empty; draw the turn arrow there,
               pointing at the player to move (down for red, up for blue). */
            body[k++] = p->turn == RED ? 'd' : 'u';
        }
    }
    body[k] = '\0';
    AutoGUIMakePositionString(p->turn == RED ? 1 : 2, body, buf);
}

static int CardFromAutoGUIChar(char ch) {
    if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
    for (int c = 0; c < NUM_CARDS; c++)
        if (kCardAutoGUIChars[c] == ch) return c;
    return -1;
}

POSITION StringToPosition(char *positionString) {
    int turn;
    char *body;
    if (!ParseStandardOnelinePositionString(positionString, &turn, &body)) return NULL_POSITION;
    if ((turn != 1 && turn != 2) || (int)strlen(body) != NSQ + 6) return NULL_POSITION;

    OPos p;
    p.turn = turn == 1 ? RED : BLUE;
    int counts[128] = {0};
    for (int i = 0; i < NSQ; i++) {
        char ch = body[i];
        if (ch != '-' && ch != 'p' && ch != 'm' && ch != 'P' && ch != 'M') return NULL_POSITION;
        p.board[i] = ch;
        counts[(int)ch]++;
    }
    if (counts['m'] > 1 || counts['M'] > 1 || counts['m'] + counts['M'] == 0) return NULL_POSITION;
    if (counts['p'] > NPAWNS || counts['P'] > NPAWNS) return NULL_POSITION;

    for (int c = 0; c < NUM_CARDS; c++) p.owner[c] = -1;
    for (int slot = 0; slot < 6; slot++) {
        char ch = body[NSQ + slot];
        int player = slot < 3 ? BLUE : RED;
        int queued = slot % 3 == 2;
        if (ch == '-' || ch == 'u' || ch == 'd') { /* empty slot, or the turn arrow */
            if (!queued) return NULL_POSITION;
            continue;
        }
        int c = CardFromAutoGUIChar(ch);
        if (c < 0 || p.owner[c] != -1) return NULL_POSITION;
        if (queued && player != p.turn) return NULL_POSITION;
        p.owner[c] = queued ? QUEUE : player;
    }
    for (int c = 0; c < NUM_CARDS; c++)
        if (p.owner[c] < 0) return NULL_POSITION;
    if (CardStateOf(p.owner) < 0) return NULL_POSITION;

    TIER tier;
    TIERPOSITION tierpos;
    PosToTier(&p, &tier, &tierpos);
    gInitializeHashWindow(tier, FALSE);
    return gHashToWindowPosition(tierpos, tier);
}

void PositionToAutoGUIString(POSITION position, char *autoguiPositionStringBuffer) {
    OPos p;
    Unhash(position, &p);
    PosToString(&p, autoguiPositionStringBuffer);
}

/* Matches GamesmanPy's AutoGUI moves. Card centers follow the board:
   blue hand NSQ, NSQ+1, blue queue NSQ+2, red hand NSQ+3, NSQ+4, red
   queue NSQ+5. A piece move is shown after its card is selected. */
void MoveToAutoGUIString(POSITION position, MOVE move, char *autoguiMoveStringBuffer) {
    OPos p;
    Unhash(position, &p);
    int card = MOVE_CARD(move), from = MOVE_FROM(move), to = MOVE_TO(move);
    int hand[2];
    SortedHand(&p, p.turn, hand);
    int slot = (hand[0] == card) ? 0 : 1;
    int center = (p.turn == RED ? NSQ + 3 : NSQ) + slot;
    if (from == to)
        snprintf(autoguiMoveStringBuffer, MAX_MOVE_STRING_LENGTH, "A_-_%d_x", center);
    else
        snprintf(autoguiMoveStringBuffer, MAX_MOVE_STRING_LENGTH, "S_%d_M_%d_%d_x", center, from, to);
}

/*********** TEXT UI ***********/

static void SquareName(int sq, char *out) {
    out[0] = (char)('a' + sq % COLS);
    out[1] = (char)('0' + (ROWS - sq / COLS));
    out[2] = '\0';
}

void MoveToString(MOVE move, char *moveStringBuffer) {
    int card = MOVE_CARD(move), from = MOVE_FROM(move), to = MOVE_TO(move);
    if (from == to) {
        snprintf(moveStringBuffer, MAX_MOVE_STRING_LENGTH, "%c", kCardTextChars[card]);
    } else {
        char a[3], b[3];
        SquareName(from, a);
        SquareName(to, b);
        snprintf(moveStringBuffer, MAX_MOVE_STRING_LENGTH, "%c%s%s", kCardTextChars[card], a, b);
    }
}

void PrintPosition(POSITION position, STRING playerName, BOOLEAN usersTurn) {
    OPos p;
    Unhash(position, &p);
    printf("\n");
    for (int row = 0; row < ROWS; row++) {
        printf("   %d  ", ROWS - row);
        for (int col = 0; col < COLS; col++) printf("%c ", p.board[row * COLS + col]);
        printf("\n");
    }
    printf("      ");
    for (int col = 0; col < COLS; col++) printf("%c ", 'a' + col);
    printf("\n\n");
    for (int side = 0; side < 2; side++) {
        int player = side == 0 ? BLUE : RED;
        int hand[2];
        SortedHand(&p, player, hand);
        printf("   %s (%s) cards: %s, %s", player == RED ? "Red" : "Blue",
               player == RED ? "p/m" : "P/M", kCardNames[hand[0]], kCardNames[hand[1]]);
        if (p.turn == player) printf("   [next card: %s]", kCardNames[QueuedCard(&p)]);
        printf("\n");
    }
    printf("\n   %s to move. %s\n", p.turn == RED ? "Red" : "Blue", GetPrediction(position, playerName, usersTurn));
}

void PrintComputersMove(MOVE computersMove, STRING computersName) {
    char buf[MAX_MOVE_STRING_LENGTH];
    MoveToString(computersMove, buf);
    printf("%s's move: %s\n", computersName, buf);
}

USERINPUT GetAndPrintPlayersMove(POSITION position, MOVE *move, STRING playerName) {
    USERINPUT ret;
    do {
        printf("%8s's move [(u)ndo/<card><from><to>, e.g. ha1a2]: ", playerName);
        ret = HandleDefaultTextInput(position, move, playerName);
        if (ret != Continue) return ret;
    } while (TRUE);
    return Continue;
}

static int CardFromTextChar(char ch) {
    for (int c = 0; c < NUM_CARDS; c++)
        if (kCardTextChars[c] == ch) return c;
    return -1;
}

static int ParseSquare(const char *s) {
    int col = s[0] - 'a', row = ROWS - (s[1] - '0');
    if (col < 0 || col >= COLS || row < 0 || row >= ROWS) return -1;
    return row * COLS + col;
}

BOOLEAN ValidTextInput(STRING input) {
    size_t len = strlen(input);
    if (len == 0 || CardFromTextChar(input[0]) < 0) return FALSE;
    if (len == 1) return TRUE;
    return len == 5 && ParseSquare(input + 1) >= 0 && ParseSquare(input + 3) >= 0;
}

MOVE ConvertTextInputToMove(STRING input) {
    int card = CardFromTextChar(input[0]);
    if (strlen(input) == 1) return MAKE_MOVE(card, 0, 0);
    return MAKE_MOVE(card, ParseSquare(input + 1), ParseSquare(input + 3));
}

/*********** VARIANT API ***********/

int NumberOfOptions(void) { return 4; }

int getOption(void) { return gVariant; }

void setOption(int option) {
    if (option < 1 || option > 4) return;
    gVariant = option;
    InitTables();
    ApplyVariant();
    if (gReach != NULL) {
        free(gReach);
        gReach = NULL;
    }
}

void GameSpecificMenu(void) {
    static const char *names[4] = {"3x4", "3x4_balanced", "4x4", "4x4_balanced"};
    while (TRUE) {
        printf("\n\t----- Game-specific options for Onitama -----\n\n");
        for (int i = 0; i < 4; i++)
            printf("\t%d)\t%s%s\n", i + 1, names[i], gVariant == i + 1 ? " (current)" : "");
        printf("\n\tb)\t(B)ack to the previous menu\n\nSelect an option: ");
        char c = GetMyChar();
        if (c >= '1' && c <= '4') {
            setOption(c - '0');
            return;
        }
        if (c == 'b' || c == 'B') return;
        printf("\nInvalid option!\n");
    }
}
