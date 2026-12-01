/************************************************************************
**
** NAME:        mrota.c
**
** DESCRIPTION: Rota
**
** AUTHOR:      GamesmanPy version by Sumedh Borkar and kevin
**              (markminghui90); C port by Kai Chen
**
** DATE:        2026-11-28
**
** RULES:       Rota is played on a circle of 8 spaces with a 9th space
**              in the middle. The centre touches every space on the
**              circle, and each circle space also touches its two
**              neighbours on the circle. Each player has 3 pieces.
**              Players alternate placing their pieces on empty spaces
**              until all 6 pieces are on the board. After that, a turn
**              is sliding one of your pieces to an adjacent empty space.
**              Three of your pieces in a row wins: either a straight
**              line through the centre, or three consecutive spaces on
**              the circle.
**
** NOTES:       This module mirrors the GamesmanPy implementation
**              (games/src/games/rota.py on the fa26-rota branch). The
**              board indices, the AutoGUI position strings and the
**              AutoGUI move strings are byte-identical to the Py
**              version so the same image AutoGUI can be used.
**
**              Board indices (the circle is 0,1,2,5,8,7,6,3):
**                    0   1   2
**                    3   4   5
**                    6   7   8
**
************************************************************************/

#include "gamesman.h"

CONST_STRING kAuthorName = "Sumedh Borkar, kevin (GamesmanPy); Kai Chen (C port)";
CONST_STRING kGameName = "Rota";
CONST_STRING kDBName = "rota";

/* Position hash: turn + 2 * (base-3 board), cell i has weight 3^i.
   3^9 * 2 = 39366 positions. */
POSITION gNumberOfPositions = 39366;
POSITION gInitialPosition = 0;

BOOLEAN kPartizan = TRUE;
BOOLEAN kTieIsPossible = FALSE;
BOOLEAN kLoopy = TRUE;
BOOLEAN kSupportsSymmetries = FALSE;

POSITION kBadPosition = -1;
BOOLEAN kDebugDetermineValue = FALSE;

BOOLEAN kGameSpecificMenu = FALSE;
BOOLEAN kDebugMenu = FALSE;

CONST_STRING kHelpGraphicInterface = "";

CONST_STRING kHelpTextInterface =
"The spaces are numbered 0-8 as shown next to the board. While pieces are\n\
still being placed, type the number of an empty space (e.g. 4). Once all six\n\
pieces are on the board, type the space you move from and the space you move\n\
to, separated by a dash (e.g. 1-4).";

CONST_STRING kHelpOnYourTurn =
"If you still have pieces to place, put one on any empty space. Otherwise,\n\
slide one of your pieces to an empty space next to it: along the circle, or\n\
between the circle and the centre.";

CONST_STRING kHelpStandardObjective =
"Get three of your pieces in a row, either in a straight line through the\n\
centre or on three consecutive spaces of the circle.";

CONST_STRING kHelpReverseObjective =
"Force your opponent to get three of their pieces in a row, either in a\n\
straight line through the centre or on three consecutive spaces of the circle.";

CONST_STRING kHelpTieOccursWhen =
"A tie is not possible, but the game can go on forever (a draw) if neither\n\
player can force three in a row.";

CONST_STRING kHelpExample = "";

void *gGameSpecificTclInit = NULL;
void SetTclCGameSpecificOptions(int theOptions[]) { (void)theOptions; }

/*********** Game constants and helpers ***********/

#define BOARD_SIZE 9
#define CENTER 4
#define EMPTY_CELL 0
#define X_CELL 1
#define O_CELL 2
#define PLACE_PIECES 6

/* Move encoding, the same as GamesmanPy:
   placement on d: d (0-8)
   slide from s to d: 10 + 10 * s + d */
#define IS_PLACEMENT(m) ((m) < 10)
#define MOVE_FROM(m) (((m) - 10) / 10)
#define MOVE_TO(m) (IS_PLACEMENT(m) ? (m) : ((m) - 10) % 10)

static const char kCellChars[3] = {'-', 'X', 'O'};
static const int kRing[8] = {0, 1, 2, 5, 8, 7, 6, 3};

/* Neighbour lists. Ring cells: previous on ring, next on ring, centre
   (same order as the Py NEIGHBORS table). Centre: the whole ring. */
static int gNeighbors[BOARD_SIZE][8];
static int gNumNeighbors[BOARD_SIZE];

/* Four diameters, then the 8 runs of three consecutive ring cells. */
static int gLines[12][3];

static void Unhash(POSITION position, int board[BOARD_SIZE], int *turn) {
    *turn = (int)(position & 1);
    position >>= 1;
    for (int i = 0; i < BOARD_SIZE; i++) {
        board[i] = (int)(position % 3);
        position /= 3;
    }
}

static POSITION Hash(const int board[BOARD_SIZE], int turn) {
    POSITION p = 0;
    for (int i = BOARD_SIZE - 1; i >= 0; i--) {
        p = p * 3 + board[i];
    }
    return p * 2 + turn;
}

static BOOLEAN HasLine(const int board[BOARD_SIZE]) {
    for (int l = 0; l < 12; l++) {
        int a = board[gLines[l][0]];
        if (a != EMPTY_CELL && a == board[gLines[l][1]] && a == board[gLines[l][2]]) {
            return TRUE;
        }
    }
    return FALSE;
}

/*********** Core functions ***********/

void InitializeGame(void) {
    gCanonicalPosition = NULL;
    gPositionToStringFunPtr = NULL;

    for (int idx = 0; idx < 8; idx++) {
        int cell = kRing[idx];
        gNeighbors[cell][0] = kRing[(idx + 7) % 8];
        gNeighbors[cell][1] = kRing[(idx + 1) % 8];
        gNeighbors[cell][2] = CENTER;
        gNumNeighbors[cell] = 3;
        gNeighbors[CENTER][idx] = cell;
    }
    gNumNeighbors[CENTER] = 8;

    static const int diameters[4][3] = {{0, 4, 8}, {2, 4, 6}, {3, 4, 5}, {1, 4, 7}};
    for (int l = 0; l < 4; l++) {
        for (int k = 0; k < 3; k++) gLines[l][k] = diameters[l][k];
    }
    for (int i = 0; i < 8; i++) {
        for (int k = 0; k < 3; k++) gLines[4 + i][k] = kRing[(i + k) % 8];
    }

    gInitialPosition = 0;
}

MOVELIST *GenerateMoves(POSITION position) {
    MOVELIST *moves = NULL;
    int board[BOARD_SIZE], turn;
    Unhash(position, board, &turn);

    int filled = 0;
    for (int i = 0; i < BOARD_SIZE; i++) {
        if (board[i] != EMPTY_CELL) filled++;
    }

    /* CreateMovelistNode prepends, so walk backwards to keep the Py order. */
    if (filled < PLACE_PIECES) {
        for (int i = BOARD_SIZE - 1; i >= 0; i--) {
            if (board[i] == EMPTY_CELL) moves = CreateMovelistNode(i, moves);
        }
        return moves;
    }

    int mine = (turn == 0) ? X_CELL : O_CELL;
    for (int i = BOARD_SIZE - 1; i >= 0; i--) {
        if (board[i] != mine) continue;
        for (int k = gNumNeighbors[i] - 1; k >= 0; k--) {
            int n = gNeighbors[i][k];
            if (board[n] == EMPTY_CELL) moves = CreateMovelistNode(10 + 10 * i + n, moves);
        }
    }
    return moves;
}

POSITION DoMove(POSITION position, MOVE move) {
    int board[BOARD_SIZE], turn;
    Unhash(position, board, &turn);
    if (!IS_PLACEMENT(move)) {
        board[MOVE_FROM(move)] = EMPTY_CELL;
    }
    board[MOVE_TO(move)] = (turn == 0) ? X_CELL : O_CELL;
    return Hash(board, 1 - turn);
}

/* As in GamesmanPy: any three in a row is a loss for the player to move,
   since only the player who just moved can have made it. */
VALUE Primitive(POSITION position) {
    int board[BOARD_SIZE], turn;
    Unhash(position, board, &turn);
    return HasLine(board) ? lose : undecided;
}

POSITION GetCanonicalPosition(POSITION position) {
    return position;
}

/*********** Text interface ***********/

void PrintPosition(POSITION position, STRING playerName, BOOLEAN usersTurn) {
    int board[BOARD_SIZE], turn;
    Unhash(position, board, &turn);
    char c[BOARD_SIZE];
    for (int i = 0; i < BOARD_SIZE; i++) {
        c[i] = (board[i] == EMPTY_CELL) ? '.' : kCellChars[board[i]];
    }
    printf("\n");
    printf("        %c --- %c --- %c          0 --- 1 --- 2\n", c[0], c[1], c[2]);
    printf("        | \\   |   / |          | \\   |   / |\n");
    printf("        |   \\ | /   |          |   \\ | /   |\n");
    printf("        %c --- %c --- %c          3 --- 4 --- 5\n", c[3], c[4], c[5]);
    printf("        |   / | \\   |          |   / | \\   |\n");
    printf("        | /   |   \\ |          | /   |   \\ |\n");
    printf("        %c --- %c --- %c          6 --- 7 --- 8\n", c[6], c[7], c[8]);
    printf("\n  The outer square is the circle (0-1-2-5-8-7-6-3); 4 is the centre.\n");
    printf("  %s's turn (%c).  %s\n\n", playerName, turn == 0 ? 'X' : 'O',
           GetPrediction(position, playerName, usersTurn));
}

USERINPUT GetAndPrintPlayersMove(POSITION position, MOVE *move, STRING playerName) {
    USERINPUT ret;
    do {
        printf("%8s's move [(undo)/<to>/<from>-<to>] : ", playerName);
        ret = HandleDefaultTextInput(position, move, playerName);
        if (ret != Continue) return ret;
    } while (TRUE);
    return Continue;
}

BOOLEAN ValidTextInput(STRING input) {
    if (input[0] >= '0' && input[0] <= '8') {
        if (input[1] == '\0') return TRUE;
        return input[1] == '-' && input[2] >= '0' && input[2] <= '8' && input[3] == '\0';
    }
    return FALSE;
}

MOVE ConvertTextInputToMove(STRING input) {
    if (input[1] == '\0') return input[0] - '0';
    return 10 + 10 * (input[0] - '0') + (input[2] - '0');
}

/* Same as the GamesmanPy readable move string. */
void MoveToString(MOVE move, char *moveStringBuffer) {
    if (IS_PLACEMENT(move)) {
        snprintf(moveStringBuffer, MAX_MOVE_STRING_LENGTH, "%d", (int)move);
    } else {
        snprintf(moveStringBuffer, MAX_MOVE_STRING_LENGTH, "%d-%d", (int)MOVE_FROM(move), (int)MOVE_TO(move));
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
    return 1;
}

int getOption(void) {
    return 1;
}

void setOption(int option) {
    (void)option;
}

void GameSpecificMenu(void) {}

/*********** Position and move strings ***********/

/* "<turn>_<9 cells>", turn '1' = X to move, '2' = O to move, cells '-XO'.
   Identical to the GamesmanPy AUTOGUI string. */
POSITION StringToPosition(char *positionString) {
    int turn;
    char *boardString;
    if (!ParseStandardOnelinePositionString(positionString, &turn, &boardString)) {
        return NULL_POSITION;
    }
    if (strlen(boardString) != BOARD_SIZE) return NULL_POSITION;
    int board[BOARD_SIZE];
    for (int i = 0; i < BOARD_SIZE; i++) {
        switch (boardString[i]) {
            case '-': board[i] = EMPTY_CELL; break;
            case 'X': board[i] = X_CELL; break;
            case 'O': board[i] = O_CELL; break;
            default: return NULL_POSITION;
        }
    }
    return Hash(board, turn == 1 ? 0 : 1);
}

void PositionToAutoGUIString(POSITION position, char *autoguiPositionStringBuffer) {
    int board[BOARD_SIZE], turn;
    Unhash(position, board, &turn);
    char boardString[BOARD_SIZE + 1];
    for (int i = 0; i < BOARD_SIZE; i++) boardString[i] = kCellChars[board[i]];
    boardString[BOARD_SIZE] = '\0';
    AutoGUIMakePositionString(turn == 0 ? 1 : 2, boardString, autoguiPositionStringBuffer);
}

/* "A_-_<to>_x" for a placement, "M_<from>_<to>_x" for a slide. */
void MoveToAutoGUIString(POSITION position, MOVE move, char *autoguiMoveStringBuffer) {
    (void)position;
    if (IS_PLACEMENT(move)) {
        AutoGUIMakeMoveButtonStringA('-', (unsigned int)move, 'x', autoguiMoveStringBuffer);
    } else {
        AutoGUIMakeMoveButtonStringM((unsigned int)MOVE_FROM(move), (unsigned int)MOVE_TO(move), 'x', autoguiMoveStringBuffer);
    }
}
