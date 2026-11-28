/************************************************************************
**
** NAME:        mboop.c
**
** DESCRIPTION: Boop (4x4, three pieces per player)
**
** AUTHOR:      GamesmanPy version by Valentina and farhad.sofi;
**              C port by Kai Chen
**
** DATE:        2026-11-28
**
** RULES:       Each player has three pieces, which start off the board
**              as kittens. On your turn, place one of your off-board
**              pieces (a kitten or a cat) on an empty square. Every
**              piece next to it (in all 8 directions) is pushed one
**              square away, unless the square behind it is occupied;
**              a piece pushed off the edge goes back to its owner. A
**              kitten cannot push a cat. If you then have three cats
**              in a row (or all three of your pieces on the board are
**              cats), you win. Otherwise, if three of your pieces are in
**              a row you must take one such line off the board, and it
**              comes back as cats; if all three of your pieces are on
**              the board you may instead take back any one of them as a
**              cat.
**
** NOTES:       This module mirrors the GamesmanPy implementation
**              (games/src/games/boop.py on the fa26-boop branch), variant
**              "4x4-3pieces-original". The AutoGUI position and move
**              strings are byte-identical to the Py version.
**
**              Squares are numbered row by row from A1 (0) to D4 (15),
**              A1 being the bottom-left corner of the text board.
**
************************************************************************/

#include "gamesman.h"

CONST_STRING kAuthorName = "Valentina, farhad.sofi (GamesmanPy); Kai Chen (C port)";
CONST_STRING kGameName = "Boop";
CONST_STRING kDBName = "boop";

POSITION gNumberOfPositions = 0; /* set in InitializeGame() */
POSITION gInitialPosition = 0;

BOOLEAN kPartizan = TRUE;
BOOLEAN kTieIsPossible = FALSE;
BOOLEAN kLoopy = TRUE;
BOOLEAN kSupportsSymmetries = TRUE;

POSITION kBadPosition = -1;
BOOLEAN kDebugDetermineValue = FALSE;

BOOLEAN kGameSpecificMenu = FALSE;
BOOLEAN kDebugMenu = FALSE;

CONST_STRING kHelpGraphicInterface = "";

CONST_STRING kHelpTextInterface =
"Type the piece and the square, e.g. 'K A1' for a kitten or 'C B2' for a cat.\n\
If the move also takes pieces back, add '/' and those squares, e.g.\n\
'K C1 / A1 B1 C1'. Type '?' to see the legal moves.";

CONST_STRING kHelpOnYourTurn =
"Place one of your off-board kittens or cats on an empty square. Pieces next\n\
to it are pushed one square away unless blocked; kittens cannot push cats.\n\
Three of your pieces in a row come back as cats; with all three of your pieces\n\
on the board you may take back any one of them as a cat instead.";

CONST_STRING kHelpStandardObjective =
"Get three cats in a row, or have all three of your pieces on the board be cats.";

CONST_STRING kHelpReverseObjective =
"Force your opponent to get three cats in a row, or to have all three of their\n\
pieces on the board be cats.";

CONST_STRING kHelpTieOccursWhen =
"A tie is not possible, but the game can go on forever (a draw).";

CONST_STRING kHelpExample = "";

void *gGameSpecificTclInit = NULL;
void SetTclCGameSpecificOptions(int theOptions[]) { (void)theOptions; }

/*********** Constants ***********/

#define SIZE 4
#define CELLS 16
#define PIECES 3
#define PLACEMENTS (2 * CELLS)
#define ALL ((1u << CELLS) - 1)

typedef unsigned int Mask;

/* Pieces: 0 player 1 kitten, 1 player 1 cat, 2 player 2 kitten, 3 player 2 cat. */
typedef struct {
    Mask m[4];
    int supply[4];
    int turn; /* 1 or 2 */
} State;

static Mask gLines[24];
static int gNumLines = 0;
/* Push targets per square: adjacent square and the square behind it (0 if off board). */
static int gNumTargets[CELLS];
static Mask gTargetSrc[CELLS][8], gTargetDst[CELLS][8];
static int gSym[8][CELLS];

/*********** Hashing ***********/

/* Dense rank: player 1's squares (a <= 3) with a kitten/cat bit each, then
   player 2's squares among the rest (b <= 3) with their bits, then the
   number of cats each player has off the board, then the turn. */
static POSITION gChoose[CELLS + 1][CELLS + 1];
static POSITION gOffset[4][4];

static POSITION BlockSize(int a, int b) {
    return gChoose[CELLS][a] * (1u << a) * gChoose[CELLS - a][b] * (1u << b) * (4 - a) * (4 - b);
}

static POSITION SubsetRank(Mask m) { /* colex */
    POSITION r = 0;
    int i = 0;
    for (; m; m &= m - 1, i++) r += gChoose[__builtin_ctz(m)][i + 1];
    return r;
}

static Mask SubsetUnrank(POSITION r, int k) {
    Mask m = 0;
    for (int i = k; i >= 1; i--) {
        int e = i - 1;
        while (gChoose[e + 1][i] <= r) e++;
        r -= gChoose[e][i];
        m |= 1u << e;
    }
    return m;
}

/* Compress / expand mask b onto the squares not in a. */
static Mask Compress(Mask b, Mask a) {
    Mask r = 0;
    int j = 0;
    for (int s = 0; s < CELLS; s++) {
        if (a >> s & 1) continue;
        if (b >> s & 1) r |= 1u << j;
        j++;
    }
    return r;
}

static Mask Expand(Mask r, Mask a) {
    Mask b = 0;
    int j = 0;
    for (int s = 0; s < CELLS; s++) {
        if (a >> s & 1) continue;
        if (r >> j & 1) b |= 1u << s;
        j++;
    }
    return b;
}

static Mask CatBits(Mask set, Mask cats) {
    Mask r = 0;
    int i = 0;
    for (; set; set &= set - 1, i++) if (cats >> __builtin_ctz(set) & 1) r |= 1u << i;
    return r;
}

static Mask CatsFromBits(Mask set, Mask bits) {
    Mask r = 0;
    int i = 0;
    for (; set; set &= set - 1, i++) if (bits >> i & 1) r |= 1u << __builtin_ctz(set);
    return r;
}

static POSITION Hash(const State *s) {
    Mask A = s->m[0] | s->m[1], B = s->m[2] | s->m[3];
    int a = __builtin_popcount(A), b = __builtin_popcount(B);
    POSITION idx = SubsetRank(A);
    idx = idx * (1u << a) + CatBits(A, s->m[1]);
    idx = idx * gChoose[CELLS - a][b] + SubsetRank(Compress(B, A));
    idx = idx * (1u << b) + CatBits(B, s->m[3]);
    idx = idx * (4 - a) + s->supply[1];
    idx = idx * (4 - b) + s->supply[3];
    return (gOffset[a][b] + idx) * 2 + (s->turn - 1);
}

static void Unhash(POSITION p, State *s) {
    s->turn = (int)(p % 2) + 1;
    p /= 2;
    int a = 3, b = 3;
    for (int x = 0; x < 4; x++) {
        for (int y = 0; y < 4; y++) {
            if (gOffset[x][y] <= p && p < gOffset[x][y] + BlockSize(x, y)) { a = x; b = y; }
        }
    }
    POSITION idx = p - gOffset[a][b];
    s->supply[3] = (int)(idx % (4 - b)); idx /= (4 - b);
    s->supply[1] = (int)(idx % (4 - a)); idx /= (4 - a);
    Mask bbits = (Mask)(idx % (1u << b)); idx /= (1u << b);
    POSITION rb = idx % gChoose[CELLS - a][b]; idx /= gChoose[CELLS - a][b];
    Mask abits = (Mask)(idx % (1u << a)); idx /= (1u << a);
    Mask A = SubsetUnrank(idx, a);
    Mask B = Expand(SubsetUnrank(rb, b), A);
    s->m[1] = CatsFromBits(A, abits);
    s->m[0] = A & ~s->m[1];
    s->m[3] = CatsFromBits(B, bbits);
    s->m[2] = B & ~s->m[3];
    s->supply[0] = PIECES - a - s->supply[1];
    s->supply[2] = PIECES - b - s->supply[3];
}

/*********** Rules ***********/

static BOOLEAN CatsWin(Mask cats) {
    if (__builtin_popcount(cats) == PIECES) return TRUE;
    for (int i = 0; i < gNumLines; i++) if ((cats & gLines[i]) == gLines[i]) return TRUE;
    return FALSE;
}

/* Moves: square + 16 * kind + 32 * (squares taken back), as in Py. */
#define MOVE_SQUARE(m) ((m) % PLACEMENTS % CELLS)
#define MOVE_KIND(m) ((m) % PLACEMENTS / CELLS)
#define MOVE_SELECTED(m) ((Mask)((m) / PLACEMENTS))

typedef struct { MOVE move; State child; } Successor;

/* Py generate_successors(), in the same order. Returns the count. */
static int Successors(const State *s, Successor *out) {
    int n = 0;
    int other = 3 - s->turn;
    if (CatsWin(s->m[(other - 1) * 2 + 1])) return 0;
    Mask occupied = s->m[0] | s->m[1] | s->m[2] | s->m[3];
    Mask empty = ALL ^ occupied;
    int own = (s->turn - 1) * 2;
    for (int kind = 0; kind < 2; kind++) {
        int piece = own + kind;
        if (s->supply[piece] == 0) continue;
        for (Mask rem = empty; rem; rem &= rem - 1) {
            int sq = __builtin_ctz(rem);
            State after = *s;
            after.m[piece] |= 1u << sq;
            after.supply[piece]--;
            for (int t = 0; t < gNumTargets[sq]; t++) {
                Mask src = gTargetSrc[sq][t], dst = gTargetDst[sq][t];
                if (!(occupied & src)) continue;
                if (occupied & dst) continue;
                for (int target = 0; target < 4; target++) {
                    if (s->m[target] & src) {
                        if (kind == 0 && target % 2) break; /* a kitten cannot push a cat */
                        after.m[target] ^= src;
                        after.m[target] |= dst;
                        if (dst == 0) after.supply[target]++;
                        break;
                    }
                }
            }
            after.turn = other;
            MOVE base = sq + CELLS * kind;
            if (CatsWin(after.m[own + 1])) {
                out[n].move = base; out[n].child = after; n++;
                continue;
            }
            Mask mine = after.m[own] | after.m[own + 1];
            Mask choices[32];
            int nc = 0;
            for (int i = 0; i < gNumLines; i++) if ((mine & gLines[i]) == gLines[i]) choices[nc++] = gLines[i];
            if (__builtin_popcount(mine) == PIECES) {
                for (int i = 0; i < CELLS; i++) if (mine >> i & 1) choices[nc++] = 1u << i;
            }
            if (nc == 0) {
                out[n].move = base; out[n].child = after; n++;
            }
            for (int c = 0; c < nc; c++) {
                State g = after;
                g.m[own] &= ~choices[c];
                g.m[own + 1] &= ~choices[c];
                g.supply[own + 1] += __builtin_popcount(choices[c]);
                out[n].move = base + PLACEMENTS * (MOVE)choices[c];
                out[n].child = g;
                n++;
            }
        }
    }
    return n;
}

/*********** Core functions ***********/

POSITION GetCanonicalPosition(POSITION position);

void InitializeGame(void) {
    for (int n = 0; n <= CELLS; n++) {
        for (int k = 0; k <= CELLS; k++) {
            gChoose[n][k] = (k == 0) ? 1 : (n == 0) ? 0 : gChoose[n - 1][k - 1] + gChoose[n - 1][k];
        }
    }
    POSITION total = 0;
    for (int a = 0; a < 4; a++) {
        for (int b = 0; b < 4; b++) {
            gOffset[a][b] = total;
            total += BlockSize(a, b);
        }
    }
    gNumberOfPositions = total * 2;

    gNumLines = 0;
    static const int dirs[4][2] = {{1, 0}, {0, 1}, {1, 1}, {1, -1}};
    for (int y = 0; y < SIZE; y++) {
        for (int x = 0; x < SIZE; x++) {
            for (int d = 0; d < 4; d++) {
                int x2 = x + 2 * dirs[d][0], y2 = y + 2 * dirs[d][1];
                if (x2 < 0 || x2 >= SIZE || y2 < 0 || y2 >= SIZE) continue;
                Mask line = 0;
                for (int k = 0; k < 3; k++) line |= 1u << ((y + k * dirs[d][1]) * SIZE + x + k * dirs[d][0]);
                gLines[gNumLines++] = line;
            }
        }
    }
    for (int sq = 0; sq < CELLS; sq++) {
        int col = sq % SIZE, row = sq / SIZE, n = 0;
        for (int dx = -1; dx <= 1; dx++) {
            for (int dy = -1; dy <= 1; dy++) {
                if (!dx && !dy) continue;
                int ac = col + dx, ar = row + dy;
                if (ac < 0 || ac >= SIZE || ar < 0 || ar >= SIZE) continue;
                int dc = col + 2 * dx, dr = row + 2 * dy;
                gTargetSrc[sq][n] = 1u << (ar * SIZE + ac);
                gTargetDst[sq][n] = (dc >= 0 && dc < SIZE && dr >= 0 && dr < SIZE) ? 1u << (dr * SIZE + dc) : 0;
                n++;
            }
        }
        gNumTargets[sq] = n;
    }
    /* The 8 symmetries of the square (the Py hash_ext() group). */
    for (int t = 0; t < 8; t++) {
        for (int sq = 0; sq < CELLS; sq++) {
            int col = sq % SIZE, row = sq / SIZE;
            if (t >= 4) col = SIZE - 1 - col;
            for (int r = 0; r < t % 4; r++) { int nc = SIZE - 1 - row; row = col; col = nc; }
            gSym[t][sq] = row * SIZE + col;
        }
    }

    State s;
    memset(&s, 0, sizeof s);
    s.supply[0] = PIECES;
    s.supply[2] = PIECES;
    s.turn = 1;
    gInitialPosition = Hash(&s);

    gCanonicalPosition = GetCanonicalPosition;
    gSymmetries = TRUE;
    gPositionToStringFunPtr = NULL;
}

MOVELIST *GenerateMoves(POSITION position) {
    State s;
    Unhash(position, &s);
    Successor succ[160];
    int n = Successors(&s, succ);
    MOVELIST *moves = NULL;
    for (int i = n - 1; i >= 0; i--) moves = CreateMovelistNode(succ[i].move, moves);
    return moves;
}

POSITION DoMove(POSITION position, MOVE move) {
    State s;
    Unhash(position, &s);
    Successor succ[160];
    int n = Successors(&s, succ);
    for (int i = 0; i < n; i++) if (succ[i].move == move) return Hash(&succ[i].child);
    fprintf(stderr, "Boop: illegal move %d\n", move);
    ExitStageRight();
    return position;
}

/* As in Py: the player who just moved has won (three cats in a row, or
   three cats on the board). */
VALUE Primitive(POSITION position) {
    State s;
    Unhash(position, &s);
    int other = 3 - s.turn;
    return CatsWin(s.m[(other - 1) * 2 + 1]) ? lose : undecided;
}

/* Board images under the 8 symmetries keep the supply and the turn; the
   smallest hash is the representative. */
POSITION GetCanonicalPosition(POSITION position) {
    State s, t;
    Unhash(position, &s);
    POSITION best = position;
    t = s;
    for (int k = 1; k < 8; k++) {
        for (int p = 0; p < 4; p++) {
            Mask r = 0;
            for (Mask m = s.m[p]; m; m &= m - 1) r |= 1u << gSym[k][__builtin_ctz(m)];
            t.m[p] = r;
        }
        POSITION h = Hash(&t);
        if (h < best) best = h;
    }
    return best;
}

/*********** Text interface ***********/

static char PieceChar(const State *s, int sq) {
    for (int p = 0; p < 4; p++) if (s->m[p] >> sq & 1) return "kKlL"[p];
    return '.';
}

void PrintPosition(POSITION position, STRING playerName, BOOLEAN usersTurn) {
    State s;
    Unhash(position, &s);
    printf("\n        A   B   C   D\n      +---+---+---+---+\n");
    for (int row = SIZE - 1; row >= 0; row--) {
        printf("    %d |", row + 1);
        for (int col = 0; col < SIZE; col++) printf(" %c |", PieceChar(&s, row * SIZE + col));
        printf(" %d\n      +---+---+---+---+\n", row + 1);
    }
    printf("        A   B   C   D\n\n");
    printf("  k/K = player 1 kitten/cat, l/L = player 2 kitten/cat.\n");
    printf("  Off the board: player 1 has %d kitten(s), %d cat(s); player 2 has %d kitten(s), %d cat(s).\n",
           s.supply[0], s.supply[1], s.supply[2], s.supply[3]);
    printf("  %s's turn (player %d).  %s\n\n", playerName, s.turn, GetPrediction(position, playerName, usersTurn));
}

USERINPUT GetAndPrintPlayersMove(POSITION position, MOVE *move, STRING playerName) {
    USERINPUT ret;
    do {
        printf("%8s's move [(undo)/K A1/C B2/K C1 / A1 B1 C1] : ", playerName);
        ret = HandleDefaultTextInput(position, move, playerName);
        if (ret != Continue) return ret;
    } while (TRUE);
    return Continue;
}

static int ParseSquare(const char *t) {
    char c = t[0], r = t[1];
    if (c >= 'a' && c <= 'd') c = (char)(c - 'a' + 'A');
    if (c < 'A' || c > 'D' || r < '1' || r > '4') return -1;
    return (r - '1') * SIZE + (c - 'A');
}

/* "K A1" or "C B2", optionally "/ <squares>"; spaces are optional. */
static BOOLEAN ParseMove(STRING input, MOVE *out) {
    char buf[128];
    int n = 0;
    for (const char *p = input; *p && n < 120; p++) if (*p != ' ') buf[n++] = *p;
    buf[n] = '\0';
    if (n < 3) return FALSE;
    int kind;
    if (buf[0] == 'K' || buf[0] == 'k') kind = 0;
    else if (buf[0] == 'C' || buf[0] == 'c') kind = 1;
    else return FALSE;
    int sq = ParseSquare(buf + 1);
    if (sq < 0) return FALSE;
    Mask sel = 0;
    if (buf[3] == '/') {
        int i = 4;
        if (!buf[i]) return FALSE;
        for (; buf[i]; i += 2) {
            if (!buf[i + 1]) return FALSE;
            int g = ParseSquare(buf + i);
            if (g < 0) return FALSE;
            sel |= 1u << g;
        }
    } else if (buf[3]) {
        return FALSE;
    }
    *out = sq + CELLS * kind + PLACEMENTS * (MOVE)sel;
    return TRUE;
}

BOOLEAN ValidTextInput(STRING input) {
    MOVE m;
    return ParseMove(input, &m);
}

MOVE ConvertTextInputToMove(STRING input) {
    MOVE m = 0;
    ParseMove(input, &m);
    return m;
}

/* Same as the Py readable move string, e.g. "K A1" or "C B2 / A1 B1 C1". */
void MoveToString(MOVE move, char *moveStringBuffer) {
    int sq = MOVE_SQUARE(move), kind = MOVE_KIND(move);
    Mask sel = MOVE_SELECTED(move);
    int len = snprintf(moveStringBuffer, MAX_MOVE_STRING_LENGTH, "%c %c%d", kind ? 'C' : 'K', 'A' + sq % SIZE, sq / SIZE + 1);
    if (sel) {
        len += snprintf(moveStringBuffer + len, MAX_MOVE_STRING_LENGTH - len, " /");
        for (int i = 0; i < CELLS; i++) {
            if (sel >> i & 1) len += snprintf(moveStringBuffer + len, MAX_MOVE_STRING_LENGTH - len, " %c%d", 'A' + i % SIZE, i / SIZE + 1);
        }
    }
}

void PrintComputersMove(MOVE computersMove, STRING computersName) {
    char moveStringBuffer[MAX_MOVE_STRING_LENGTH];
    MoveToString(computersMove, moveStringBuffer);
    printf("%s's move: %s\n", computersName, moveStringBuffer);
}

void DebugMenu(void) {}

/*********** Variants ***********/

int NumberOfOptions(void) { return 1; }
int getOption(void) { return 1; }
void setOption(int option) { (void)option; }
void GameSpecificMenu(void) {}

/*********** Position and move strings ***********/

/* Py AUTOGUI: "<turn>_<16 squares '-kKlL'><p1 off-board k..K.. padded to 3>
   <p2 off-board l..L.. padded to 3>" followed by 56 '-'. */
void PositionToAutoGUIString(POSITION position, char *autoguiPositionStringBuffer) {
    State s;
    Unhash(position, &s);
    char e[CELLS + 6 + 56 + 1];
    int k = 0;
    for (int sq = 0; sq < CELLS; sq++) {
        char c = PieceChar(&s, sq);
        e[k++] = (c == '.') ? '-' : c;
    }
    for (int p = 0; p < 2; p++) {
        int start = k;
        for (int i = 0; i < s.supply[2 * p]; i++) e[k++] = p ? 'l' : 'k';
        for (int i = 0; i < s.supply[2 * p + 1]; i++) e[k++] = p ? 'L' : 'K';
        while (k < start + PIECES) e[k++] = '-';
    }
    for (int i = 0; i < 56; i++) e[k++] = '-';
    e[k] = '\0';
    AutoGUIMakePositionString(s.turn, e, autoguiPositionStringBuffer);
}

POSITION StringToPosition(char *positionString) {
    int turn;
    char *e;
    if (!ParseStandardOnelinePositionString(positionString, &turn, &e)) return NULL_POSITION;
    if (strlen(e) != CELLS + 6 + 56) return NULL_POSITION;
    State s;
    memset(&s, 0, sizeof s);
    s.turn = turn;
    for (int sq = 0; sq < CELLS; sq++) {
        switch (e[sq]) {
            case '-': break;
            case 'k': s.m[0] |= 1u << sq; break;
            case 'K': s.m[1] |= 1u << sq; break;
            case 'l': s.m[2] |= 1u << sq; break;
            case 'L': s.m[3] |= 1u << sq; break;
            default: return NULL_POSITION;
        }
    }
    for (int i = 0; i < 6; i++) {
        switch (e[CELLS + i]) {
            case '-': break;
            case 'k': if (i < 3) s.supply[0]++; else return NULL_POSITION; break;
            case 'K': if (i < 3) s.supply[1]++; else return NULL_POSITION; break;
            case 'l': if (i >= 3) s.supply[2]++; else return NULL_POSITION; break;
            case 'L': if (i >= 3) s.supply[3]++; else return NULL_POSITION; break;
            default: return NULL_POSITION;
        }
    }
    if (__builtin_popcount(s.m[0] | s.m[1]) + s.supply[0] + s.supply[1] != PIECES) return NULL_POSITION;
    if (__builtin_popcount(s.m[2] | s.m[3]) + s.supply[2] + s.supply[3] != PIECES) return NULL_POSITION;
    return Hash(&s);
}

/* Py: "A_<a|b>_<22|38 + square>_x" for a plain placement (the button sits on
   the off-board piece row), "A_<a|b>_<square>_x" when pieces are taken back. */
void MoveToAutoGUIString(POSITION position, MOVE move, char *autoguiMoveStringBuffer) {
    (void)position;
    int sq = MOVE_SQUARE(move), kind = MOVE_KIND(move);
    if (MOVE_SELECTED(move) == 0) {
        AutoGUIMakeMoveButtonStringA(kind ? 'b' : 'a', (unsigned int)((kind ? 38 : 22) + sq), 'x', autoguiMoveStringBuffer);
    } else {
        AutoGUIMakeMoveButtonStringA(kind ? 'b' : 'a', (unsigned int)sq, 'x', autoguiMoveStringBuffer);
    }
}
