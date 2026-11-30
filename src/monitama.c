/************************************************************************
**
** NAME:        monitama.c
**
** DESCRIPTION: Onitama (3x4 variants)
**
** AUTHOR:      GamesmanPy version by Jonathan Cao and LaurierKe;
**              C port by Kai Chen
**
** DATE:        2026-11-28
**
** RULES:       A small Onitama on a board of 3 columns and 4 rows. Each
**              player has a Master in the middle of their back row and
**              a Student on each side of it. There are five move cards:
**              each player holds two, and the fifth waits on the side
**              for the player to move. On your turn, pick one of your
**              two cards and move one of your pieces by one of the
**              offsets on it (seen from your side of the board), onto
**              an empty square or an enemy piece, which is captured.
**              The card you used then waits on the side for your
**              opponent, and you take the card that was waiting for you.
**              If none of your pieces can move, you still give up one
**              of your cards in the same way, without moving.
**              You win by capturing the enemy Master or by moving your
**              Master onto the middle square of the enemy back row.
**
** NOTES:       This module mirrors the GamesmanPy implementation
**              (games/src/games/onitama.py on the fa26-onitama branch):
**              same cards, variants, start position and win checks.
**              The AutoGUI position and move strings are byte-identical
**              to the Py version so the same image AutoGUI can be used.
**
**              Board squares are numbered row-major from the top-left:
**                 a  b  c
**              4  0  1  2     <- Blue (uppercase, player 2) starts here
**              3  3  4  5
**              2  6  7  8
**              1  9 10 11     <- Red (lowercase, player 1) starts here
**
************************************************************************/

#include "gamesman.h"

CONST_STRING kAuthorName = "Jonathan Cao, LaurierKe (GamesmanPy); Kai Chen (C port)";
CONST_STRING kGameName = "Onitama";
CONST_STRING kDBName = "onitama";

POSITION gNumberOfPositions = 0;  /* set in InitializeGame() */
POSITION gInitialPosition = 0;    /* set in InitializeGame() */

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
"A move is the first letter of the card you use, then the square you move\n\
from and the square you move to, written as column letter and row number.\n\
For example, 'hb1b2' uses the Horse card to move the piece on b1 to b2.\n\
If none of your pieces can move, type the name of the card you give up\n\
(e.g. 'horse').";

CONST_STRING kHelpOnYourTurn =
"Choose one of your two cards and move one of your pieces by one of the\n\
offsets on it, onto an empty square or an enemy piece (capturing it). The\n\
card you used then waits on the side for your opponent, and you take the\n\
card that was waiting for you.";

CONST_STRING kHelpStandardObjective =
"Capture your opponent's Master, or move your own Master onto the middle\n\
square of your opponent's back row.";

CONST_STRING kHelpReverseObjective =
"Get your Master captured, or let your opponent's Master reach the middle\n\
square of your back row.";

CONST_STRING kHelpTieOccursWhen =
"A tie is not possible, but the game can go on forever (a draw) if neither\n\
player can force a win.";

CONST_STRING kHelpExample = "";

void *gGameSpecificTclInit = NULL;
void SetTclCGameSpecificOptions(int theOptions[]) { (void)theOptions; }

/*********** Game constants ***********/

#define ROWS 4
#define COLS 3
#define BOARD_SIZE (ROWS * COLS)
#define NUM_CARDS 5
#define RED 0
#define BLUE 1

#define EMPTY_SQ '-'
#define RED_PAWN 'p'
#define RED_MASTER 'm'
#define BLUE_PAWN 'P'
#define BLUE_MASTER 'M'

/* The Py temples: red's master wins on (row 0, middle column),
   blue's master on (row ROWS-1, middle column). */
#define RED_GOAL (0 * COLS + COLS / 2)
#define BLUE_GOAL ((ROWS - 1) * COLS + COLS / 2)

/* Cards are indexed in alphabetical order of their Py names, which is
   also the order Py uses for "sorted(hand)". */
enum { ELEPHANT, GOOSE, HORSE, MANTIS, RAT };
static CONST_STRING kCardNames[NUM_CARDS] = {"elephant", "goose", "horse", "mantis", "rat"};
/* AutoGUI card characters (Py autogui_card_chars). Red lowercase, blue uppercase. */
static const char kCardChars[NUM_CARDS] = {'e', 'g', 'h', 'n', 'r'};

typedef struct {
    int n;
    int dx[4];
    int dy[4];
} CardMoves;

/* Offsets (dx, dy) from the Py cards, in the Py order. For red, dx > 0 is
   to the right and dy > 0 is up the board; blue's offsets are rotated
   180 degrees. */
static const CardMoves kCards3x4[NUM_CARDS] = {
    /* elephant */ {4, {-1, 1, -1, 1}, {0, 0, 1, 1}},
    /* goose    */ {4, {-1, 1, -1, 1}, {0, 0, 1, -1}},
    /* horse    */ {3, {0, -1, 0}, {1, 0, -1}},
    /* mantis   */ {3, {0, -1, 1}, {-1, 1, 1}},
    /* rat      */ {3, {0, -1, 1}, {1, 0, 1}},
};
static const CardMoves kCards3x4Balanced[NUM_CARDS] = {
    /* elephant */ {2, {-1, 1}, {0, 0}},
    /* goose    */ {2, {0, 1}, {1, -1}},
    /* horse    */ {1, {0}, {2}},
    /* mantis   */ {3, {0, -1, 1}, {-1, 1, 1}},
    /* rat      */ {2, {0, -1}, {1, 0}},
};

static const CardMoves *gCards = kCards3x4;
static int gVariant = 1; /* 1 = "3x4", 2 = "3x4_balanced" */

/* Card configuration: which card is waiting on the side (for the player to
   move) and which two of the other four are in red's hand. 5 * 6 = 30. */
#define NUM_CARD_CONFIGS 30
static int gConfigQueued[NUM_CARD_CONFIGS];
static int gConfigRedHand[NUM_CARD_CONFIGS][2];
static int gConfigBlueHand[NUM_CARD_CONFIGS][2];
static int gConfigIndex[NUM_CARDS][NUM_CARDS][NUM_CARDS]; /* [queued][red lo][red hi] */

static POSITION gNumBoards = 0;

/* Move encoding: card * 144 + from * 12 + to. from == to means the
   player cannot move any piece and only gives up the card (Py encodes this
   as a move from (0,0) to (0,0)). */
#define MAKE_MOVE(card, from, to) ((MOVE)((card) * BOARD_SIZE * BOARD_SIZE + (from) * BOARD_SIZE + (to)))
#define MOVE_CARD(m) ((int)((m) / (BOARD_SIZE * BOARD_SIZE)))
#define MOVE_FROM(m) ((int)(((m) / BOARD_SIZE) % BOARD_SIZE))
#define MOVE_TO(m) ((int)((m) % BOARD_SIZE))

typedef struct {
    char board[BOARD_SIZE + 1];
    int turn;          /* RED or BLUE, the player to move */
    int config;        /* index into the card configuration tables */
} State;

/*********** Hashing ***********/

/* A board is ranked through a sparse code built from where each piece is:
   code = ((red master * 13 + blue master) * 79 + red pawns) * 79 + blue pawns
   where a master square is 0-11 (12 = captured) and a pawn set is 0 (none),
   1 + s (one pawn on s) or 13 + k (two pawns, k-th pair). Only codes whose
   pieces are on distinct squares are valid; they are ranked densely at
   start-up, giving exactly 369583 boards.
   POSITION = (board rank * 30 + card config) * 2 + turn */
#define NO_SQ BOARD_SIZE
#define NUM_PAWN_SETS 79
#define NUM_CODES ((BOARD_SIZE + 1) * (BOARD_SIZE + 1) * NUM_PAWN_SETS * NUM_PAWN_SETS)

static int gPairIndex[BOARD_SIZE][BOARD_SIZE];
static int gPawnSetA[NUM_PAWN_SETS], gPawnSetB[NUM_PAWN_SETS]; /* NO_SQ when unused */
static int *gCodeToRank = NULL;
static int *gRankToCode = NULL;

static int PawnSetIndex(int a, int b) { /* a, b squares or NO_SQ, a < b if both */
    if (a == NO_SQ) return 0;
    if (b == NO_SQ) return 1 + a;
    return gPairIndex[a][b];
}

static void InitBoardRanking(void) {
    int k = 0;
    gPawnSetA[k] = NO_SQ; gPawnSetB[k] = NO_SQ; k++;
    for (int a = 0; a < BOARD_SIZE; a++) { gPawnSetA[k] = a; gPawnSetB[k] = NO_SQ; k++; }
    for (int a = 0; a < BOARD_SIZE; a++) {
        for (int b = a + 1; b < BOARD_SIZE; b++) {
            gPairIndex[a][b] = k;
            gPawnSetA[k] = a; gPawnSetB[k] = b; k++;
        }
    }
    if (gCodeToRank == NULL) {
        gCodeToRank = (int *)SafeMalloc(sizeof(int) * NUM_CODES);
        gRankToCode = (int *)SafeMalloc(sizeof(int) * NUM_CODES);
    }
    gNumBoards = 0;
    for (int code = 0; code < NUM_CODES; code++) {
        int bp = code % NUM_PAWN_SETS, rp = (code / NUM_PAWN_SETS) % NUM_PAWN_SETS;
        int bm = (code / (NUM_PAWN_SETS * NUM_PAWN_SETS)) % (BOARD_SIZE + 1);
        int rm = code / (NUM_PAWN_SETS * NUM_PAWN_SETS * (BOARD_SIZE + 1));
        int sq[6] = {rm, bm, gPawnSetA[rp], gPawnSetB[rp], gPawnSetA[bp], gPawnSetB[bp]};
        BOOLEAN ok = TRUE;
        for (int i = 0; i < 6 && ok; i++) {
            for (int j = i + 1; j < 6 && ok; j++) {
                if (sq[i] != NO_SQ && sq[i] == sq[j]) ok = FALSE;
            }
        }
        if (ok) {
            gCodeToRank[code] = (int)gNumBoards;
            gRankToCode[gNumBoards++] = code;
        } else {
            gCodeToRank[code] = -1;
        }
    }
}

static void Unhash(POSITION position, State *s) {
    s->turn = (int)(position % 2);
    position /= 2;
    s->config = (int)(position % NUM_CARD_CONFIGS);
    position /= NUM_CARD_CONFIGS;
    int code = gRankToCode[position];
    int bp = code % NUM_PAWN_SETS, rp = (code / NUM_PAWN_SETS) % NUM_PAWN_SETS;
    int bm = (code / (NUM_PAWN_SETS * NUM_PAWN_SETS)) % (BOARD_SIZE + 1);
    int rm = code / (NUM_PAWN_SETS * NUM_PAWN_SETS * (BOARD_SIZE + 1));
    memset(s->board, EMPTY_SQ, BOARD_SIZE);
    s->board[BOARD_SIZE] = '\0';
    if (rm != NO_SQ) s->board[rm] = RED_MASTER;
    if (bm != NO_SQ) s->board[bm] = BLUE_MASTER;
    if (gPawnSetA[rp] != NO_SQ) s->board[gPawnSetA[rp]] = RED_PAWN;
    if (gPawnSetB[rp] != NO_SQ) s->board[gPawnSetB[rp]] = RED_PAWN;
    if (gPawnSetA[bp] != NO_SQ) s->board[gPawnSetA[bp]] = BLUE_PAWN;
    if (gPawnSetB[bp] != NO_SQ) s->board[gPawnSetB[bp]] = BLUE_PAWN;
}

static POSITION Hash(const State *s) {
    int rm = NO_SQ, bm = NO_SQ, rp[2] = {NO_SQ, NO_SQ}, bp[2] = {NO_SQ, NO_SQ}, nr = 0, nb = 0;
    for (int i = 0; i < BOARD_SIZE; i++) {
        switch (s->board[i]) {
            case RED_MASTER: rm = i; break;
            case BLUE_MASTER: bm = i; break;
            case RED_PAWN: rp[nr++] = i; break;
            case BLUE_PAWN: bp[nb++] = i; break;
            default: break;
        }
    }
    int code = ((rm * (BOARD_SIZE + 1) + bm) * NUM_PAWN_SETS + PawnSetIndex(rp[0], rp[1])) * NUM_PAWN_SETS +
               PawnSetIndex(bp[0], bp[1]);
    return ((POSITION)gCodeToRank[code] * NUM_CARD_CONFIGS + s->config) * 2 + s->turn;
}

static void InitCardConfigs(void) {
    int idx = 0;
    for (int q = 0; q < NUM_CARDS; q++) {
        for (int a = 0; a < NUM_CARDS; a++) {
            for (int b = 0; b < NUM_CARDS; b++) gConfigIndex[q][a][b] = -1;
        }
    }
    for (int q = 0; q < NUM_CARDS; q++) {
        for (int a = 0; a < NUM_CARDS; a++) {
            for (int b = a + 1; b < NUM_CARDS; b++) {
                if (a == q || b == q) continue;
                gConfigQueued[idx] = q;
                gConfigRedHand[idx][0] = a;
                gConfigRedHand[idx][1] = b;
                int k = 0;
                for (int c = 0; c < NUM_CARDS; c++) {
                    if (c != q && c != a && c != b) gConfigBlueHand[idx][k++] = c;
                }
                gConfigIndex[q][a][b] = idx;
                idx++;
            }
        }
    }
}

static int ConfigFor(int queued, int r0, int r1) {
    if (r0 > r1) { int t = r0; r0 = r1; r1 = t; }
    return gConfigIndex[queued][r0][r1];
}

static BOOLEAN IsOwnPiece(char c, int player) {
    if (player == RED) return c == RED_PAWN || c == RED_MASTER;
    return c == BLUE_PAWN || c == BLUE_MASTER;
}

/*********** Core functions ***********/

void InitializeGame(void) {
    gCanonicalPosition = NULL;
    gPositionToStringFunPtr = NULL;

    InitCardConfigs();

    InitBoardRanking();
    gNumberOfPositions = gNumBoards * NUM_CARD_CONFIGS * 2;

    gCards = (gVariant == 2) ? kCards3x4Balanced : kCards3x4;

    /* Start: blue P M P on the top row, red p m p on the bottom row,
       red holds goose and horse, blue holds mantis and rat, and the
       elephant (a red card) waits for red, who moves first. */
    State s;
    memset(s.board, EMPTY_SQ, BOARD_SIZE);
    s.board[BOARD_SIZE] = '\0';
    for (int c = 0; c < COLS; c++) {
        s.board[c] = (c == COLS / 2) ? BLUE_MASTER : BLUE_PAWN;
        s.board[(ROWS - 1) * COLS + c] = (c == COLS / 2) ? RED_MASTER : RED_PAWN;
    }
    s.turn = RED;
    s.config = ConfigFor(ELEPHANT, GOOSE, HORSE);
    gInitialPosition = Hash(&s);
}

static const int *HandOf(const State *s, int player) {
    return (player == RED) ? gConfigRedHand[s->config] : gConfigBlueHand[s->config];
}

MOVELIST *GenerateMoves(POSITION position) {
    MOVELIST *moves = NULL;
    State s;
    Unhash(position, &s);
    const int *hand = HandOf(&s, s.turn);
    int sign = (s.turn == BLUE) ? -1 : 1;

    for (int h = 0; h < 2; h++) {
        int card = hand[h];
        const CardMoves *cm = &gCards[card];
        for (int k = 0; k < cm->n; k++) {
            for (int sq = 0; sq < BOARD_SIZE; sq++) {
                if (!IsOwnPiece(s.board[sq], s.turn)) continue;
                int row = sq / COLS, col = sq % COLS;
                int nr = row - cm->dy[k] * sign;
                int nc = col + cm->dx[k] * sign;
                if (nr < 0 || nr >= ROWS || nc < 0 || nc >= COLS) continue;
                if (IsOwnPiece(s.board[nr * COLS + nc], s.turn)) continue;
                moves = CreateMovelistNode(MAKE_MOVE(card, sq, nr * COLS + nc), moves);
            }
        }
    }

    if (moves == NULL) {
        for (int h = 1; h >= 0; h--) {
            moves = CreateMovelistNode(MAKE_MOVE(hand[h], 0, 0), moves);
        }
    }
    return moves;
}

POSITION DoMove(POSITION position, MOVE move) {
    State s;
    Unhash(position, &s);
    int card = MOVE_CARD(move), from = MOVE_FROM(move), to = MOVE_TO(move);
    if (from != to) {
        s.board[to] = s.board[from];
        s.board[from] = EMPTY_SQ;
    }

    /* The used card waits for the opponent; the mover takes the waiting card. */
    int queued = gConfigQueued[s.config];
    const int *red = gConfigRedHand[s.config];
    int r0 = red[0], r1 = red[1];
    if (s.turn == RED) {
        if (r0 == card) r0 = queued; else r1 = queued;
    }
    /* For a blue move red's hand is unchanged. */
    s.config = ConfigFor(card, r0, r1);
    s.turn = 1 - s.turn;
    return Hash(&s);
}

/* Same checks, in the same order, as the Py primitive(). */
VALUE Primitive(POSITION position) {
    State s;
    Unhash(position, &s);
    BOOLEAN redAlive = FALSE, blueAlive = FALSE, redInTemple = FALSE, blueInTemple = FALSE;
    for (int sq = 0; sq < BOARD_SIZE; sq++) {
        if (s.board[sq] == RED_MASTER) {
            redAlive = TRUE;
            if (sq == RED_GOAL) redInTemple = TRUE;
        } else if (s.board[sq] == BLUE_MASTER) {
            blueAlive = TRUE;
            if (sq == BLUE_GOAL) blueInTemple = TRUE;
        }
    }
    if (s.turn == RED) {
        if (blueInTemple) return lose;
        if (!redAlive) return lose;
        if (!blueAlive) return win;
        if (redInTemple) return win;
    } else {
        if (!blueAlive) return lose;
        if (redInTemple) return lose;
        if (blueInTemple) return win;
        if (!redAlive) return win;
    }
    return undecided;
}

POSITION GetCanonicalPosition(POSITION position) {
    return position;
}

/*********** Text interface ***********/

/* Draws a card as a 5x5 grid seen from the player who holds it:
   'o' is the piece, 'x' a square it can move to. */
static void CardGrid(int card, int player, char grid[5][6]) {
    for (int r = 0; r < 5; r++) {
        memset(grid[r], '.', 5);
        grid[r][5] = '\0';
    }
    grid[2][2] = 'o';
    const CardMoves *cm = &gCards[card];
    (void)player;
    for (int k = 0; k < cm->n; k++) {
        int r = 2 - cm->dy[k], c = 2 + cm->dx[k];
        if (r >= 0 && r < 5 && c >= 0 && c < 5) grid[r][c] = 'x';
    }
}

static void PrintCards(const char *label, const int *cards, int n, int player) {
    char grids[3][5][6];
    for (int i = 0; i < n; i++) CardGrid(cards[i], player, grids[i]);
    printf("  %s\n", label);
    printf("   ");
    for (int i = 0; i < n; i++) printf(" %-10s", kCardNames[cards[i]]);
    printf("\n");
    for (int r = 0; r < 5; r++) {
        printf("   ");
        for (int i = 0; i < n; i++) printf(" %s     ", grids[i][r]);
        printf("\n");
    }
}

void PrintPosition(POSITION position, STRING playerName, BOOLEAN usersTurn) {
    State s;
    Unhash(position, &s);
    printf("\n");
    for (int r = 0; r < ROWS; r++) {
        printf("        %d  ", ROWS - r);
        for (int c = 0; c < COLS; c++) printf(" %c", s.board[r * COLS + c]);
        printf("\n");
    }
    printf("            a b c\n\n");
    printf("  Red pieces are p/m (Master m), Blue pieces are P/M (Master M).\n");
    printf("  Cards are drawn from their holder's side ('o' piece, 'x' target, up = forward).\n");
    int queued = gConfigQueued[s.config];
    PrintCards("Blue's cards:", gConfigBlueHand[s.config], 2, BLUE);
    PrintCards("Red's cards:", gConfigRedHand[s.config], 2, RED);
    PrintCards(s.turn == RED ? "Waiting for Red:" : "Waiting for Blue:", &queued, 1, s.turn);
    printf("\n  %s's turn (%s).  %s\n\n", playerName, s.turn == RED ? "Red" : "Blue",
           GetPrediction(position, playerName, usersTurn));
}

USERINPUT GetAndPrintPlayersMove(POSITION position, MOVE *move, STRING playerName) {
    USERINPUT ret;
    do {
        printf("%8s's move [(undo)/<card letter><from><to>, e.g. hb1b2] : ", playerName);
        ret = HandleDefaultTextInput(position, move, playerName);
        if (ret != Continue) return ret;
    } while (TRUE);
    return Continue;
}

static int CardFromLetter(char c) {
    for (int i = 0; i < NUM_CARDS; i++) {
        if (kCardNames[i][0] == c) return i;
    }
    return -1;
}

static int CardFromName(STRING name) {
    for (int i = 0; i < NUM_CARDS; i++) {
        if (strcmp(kCardNames[i], name) == 0) return i;
    }
    return -1;
}

static int SquareFromText(char col, char row) {
    if (col < 'a' || col >= 'a' + COLS || row < '1' || row >= '1' + ROWS) return -1;
    return (ROWS - (row - '0')) * COLS + (col - 'a');
}

BOOLEAN ValidTextInput(STRING input) {
    if (CardFromName(input) >= 0) return TRUE;
    return strlen(input) == 5 && CardFromLetter(input[0]) >= 0 &&
           SquareFromText(input[1], input[2]) >= 0 && SquareFromText(input[3], input[4]) >= 0 &&
           SquareFromText(input[1], input[2]) != SquareFromText(input[3], input[4]);
}

MOVE ConvertTextInputToMove(STRING input) {
    int card = CardFromName(input);
    if (card >= 0) return MAKE_MOVE(card, 0, 0);
    return MAKE_MOVE(CardFromLetter(input[0]), SquareFromText(input[1], input[2]), SquareFromText(input[3], input[4]));
}

/* Same as the Py repr(OnitamaMove): card initial + from + to, or the card
   name for a move that only gives up the card. */
void MoveToString(MOVE move, char *moveStringBuffer) {
    int card = MOVE_CARD(move), from = MOVE_FROM(move), to = MOVE_TO(move);
    if (from == to) {
        snprintf(moveStringBuffer, MAX_MOVE_STRING_LENGTH, "%s", kCardNames[card]);
    } else {
        snprintf(moveStringBuffer, MAX_MOVE_STRING_LENGTH, "%c%c%d%c%d", kCardNames[card][0],
                 'a' + from % COLS, ROWS - from / COLS, 'a' + to % COLS, ROWS - to / COLS);
    }
}

void PrintComputersMove(MOVE computersMove, STRING computersName) {
    char moveStringBuffer[MAX_MOVE_STRING_LENGTH];
    MoveToString(computersMove, moveStringBuffer);
    printf("%s's move: %s\n", computersName, moveStringBuffer);
}

void DebugMenu(void) {}

/*********** Variants ***********/

int NumberOfOptions(void) {
    return 2;
}

int getOption(void) {
    return gVariant;
}

void setOption(int option) {
    gVariant = (option == 2) ? 2 : 1;
    gCards = (gVariant == 2) ? kCards3x4Balanced : kCards3x4;
}

void GameSpecificMenu(void) {
    char c;
    do {
        printf("\n\t----- Game-specific options for %s -----\n\n", kGameName);
        printf("\tCurrent variant: %s\n\n", gVariant == 2 ? "3x4_balanced" : "3x4");
        printf("\t1)\t3x4 card set\n");
        printf("\t2)\t3x4_balanced card set\n");
        printf("\n\tb)\t(B)ack to the main menu\n\n");
        printf("\tSelect an option: ");
        c = GetMyChar();
        switch (c) {
            case '1': setOption(1); return;
            case '2': setOption(2); return;
            case 'b': case 'B': return;
            case 'q': case 'Q': ExitStageRight(); break;
            default: printf("\n\tSorry, I don't know that option. Try another.\n"); break;
        }
    } while (TRUE);
}

/*********** Position and move strings ***********/

/* AutoGUI position string, identical to Py:
   "<turn>_<12 board chars><blue hand lo><blue hand hi><blue queued>
    <red hand lo><red hand hi><red queued>"
   turn '1' = red, '2' = blue; the queued card of the player not to move
   is '-'; blue's card characters are uppercase. */
void PositionToAutoGUIString(POSITION position, char *autoguiPositionStringBuffer) {
    State s;
    Unhash(position, &s);
    char entity[BOARD_SIZE + 7];
    memcpy(entity, s.board, BOARD_SIZE);
    int queued = gConfigQueued[s.config];
    const int *blue = gConfigBlueHand[s.config];
    const int *red = gConfigRedHand[s.config];
    entity[BOARD_SIZE + 0] = (char)(kCardChars[blue[0]] - 'a' + 'A');
    entity[BOARD_SIZE + 1] = (char)(kCardChars[blue[1]] - 'a' + 'A');
    entity[BOARD_SIZE + 2] = (s.turn == BLUE) ? (char)(kCardChars[queued] - 'a' + 'A') : '-';
    entity[BOARD_SIZE + 3] = kCardChars[red[0]];
    entity[BOARD_SIZE + 4] = kCardChars[red[1]];
    entity[BOARD_SIZE + 5] = (s.turn == RED) ? kCardChars[queued] : '-';
    entity[BOARD_SIZE + 6] = '\0';
    AutoGUIMakePositionString(s.turn == RED ? 1 : 2, entity, autoguiPositionStringBuffer);
}

static int CardFromChar(char c, int upper) {
    for (int i = 0; i < NUM_CARDS; i++) {
        char want = upper ? (char)(kCardChars[i] - 'a' + 'A') : kCardChars[i];
        if (want == c) return i;
    }
    return -1;
}

POSITION StringToPosition(char *positionString) {
    int turn;
    char *entity;
    if (!ParseStandardOnelinePositionString(positionString, &turn, &entity)) {
        return NULL_POSITION;
    }
    if (strlen(entity) != BOARD_SIZE + 6) return NULL_POSITION;
    State s;
    int counts[256] = {0};
    for (int i = 0; i < BOARD_SIZE; i++) {
        char c = entity[i];
        if (c != EMPTY_SQ && c != RED_PAWN && c != RED_MASTER && c != BLUE_PAWN && c != BLUE_MASTER) {
            return NULL_POSITION;
        }
        counts[(unsigned char)c]++;
        s.board[i] = c;
    }
    s.board[BOARD_SIZE] = '\0';
    if (counts[RED_MASTER] > 1 || counts[BLUE_MASTER] > 1 || counts[RED_PAWN] > 2 || counts[BLUE_PAWN] > 2) {
        return NULL_POSITION;
    }
    s.turn = (turn == 1) ? RED : BLUE;
    int b0 = CardFromChar(entity[BOARD_SIZE + 0], 1);
    int b1 = CardFromChar(entity[BOARD_SIZE + 1], 1);
    int r0 = CardFromChar(entity[BOARD_SIZE + 3], 0);
    int r1 = CardFromChar(entity[BOARD_SIZE + 4], 0);
    int q = (s.turn == BLUE) ? CardFromChar(entity[BOARD_SIZE + 2], 1) : CardFromChar(entity[BOARD_SIZE + 5], 0);
    char otherQueued = (s.turn == BLUE) ? entity[BOARD_SIZE + 5] : entity[BOARD_SIZE + 2];
    if (b0 < 0 || b1 < 0 || r0 < 0 || r1 < 0 || q < 0 || otherQueued != '-') return NULL_POSITION;
    if (r0 == r1 || b0 == b1) return NULL_POSITION;
    int config = ConfigFor(q, r0, r1);
    if (config < 0) return NULL_POSITION;
    const int *blue = gConfigBlueHand[config];
    if (!((blue[0] == b0 && blue[1] == b1) || (blue[0] == b1 && blue[1] == b0))) return NULL_POSITION;
    s.config = config;
    return Hash(&s);
}

/* Identical to Py: "S_<card slot>_M_<from>_<to>_x" (the arrow is shown
   once the card is selected), or "A_-_<card slot>_x" for giving up a card.
   Card slots: blue hand 12, 13; red hand 15, 16 (sorted by card name). */
void MoveToAutoGUIString(POSITION position, MOVE move, char *autoguiMoveStringBuffer) {
    State s;
    Unhash(position, &s);
    const int *hand = HandOf(&s, s.turn);
    int card = MOVE_CARD(move), from = MOVE_FROM(move), to = MOVE_TO(move);
    int slot = (hand[0] == card) ? 0 : 1;
    int handStart = (s.turn == RED) ? 15 : 12;
    if (from == to) {
        AutoGUIMakeMoveButtonStringA('-', (unsigned int)(handStart + slot), 'x', autoguiMoveStringBuffer);
    } else {
        snprintf(autoguiMoveStringBuffer, MAX_MOVE_STRING_LENGTH, "S_%d_M_%d_%d_x", handStart + slot, from, to);
    }
}
