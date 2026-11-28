/************************************************************************
**
** NAME:        mbug.c
**
** DESCRIPTION: Bug
**
** AUTHOR:      GamesmanPy version by Manlin Zhang, Lachlan Watts-Tobin
**              and Samantha Weiss; C port by Kai Chen
**
** DATE:        2026-11-28
**
** RULES:       Bug is played on a hexagonal board of 19 cells (rows of
**              3, 4, 5, 4, 3). A "bug" is a connected group of cells of
**              one colour. On your turn you place one cell of your
**              colour on an empty cell that does not touch two of your
**              bugs, and that does not make a bug larger than the
**              largest bug on the board. Then, while one of your bugs
**              touches an enemy bug of exactly the same shape (rotations
**              and reflections allowed), it eats every such enemy bug
**              next to it and grows by one cell; a bug may only eat if
**              it has a cell to grow into that does not touch another
**              of your bugs. Your turn ends when no bug of yours can
**              eat. A player who cannot place on their turn wins
**              (variant "regular") or loses (variant "reversed").
**
** NOTES:       This module mirrors the GamesmanPy implementation
**              (games/src/games/bug.py on the fa26-bug branch),
**              including its fixed eating order: the eater is always
**              the player's bug with the lowest-numbered cell on the
**              board turned to its standard orientation (the smallest
**              of its 12 symmetric images), so moves are generated on
**              the standard orientation and mapped back. The move list,
**              the AutoGUI position strings and the AutoGUI half-move
**              strings are byte-identical to the Py version.
**
**              A move lists its tiles (1-19, reading order): first the
**              placement, then each growth. Its readable string is the
**              Py move number, e.g. 2140915 = player 2 places on 14,
**              grows onto 9, then onto 15. Multi-tile moves are also
**              exposed to the AutoGUI as part-moves, one tile at a
**              time, like the Py half-moves.
**
**              Positions are cell digits (0 empty, 1 player 1, 2 player
**              2) read as a base-3 number, times 2, plus 1 when player 1
**              is to move -- the Py hash_ext() key, before symmetry
**              reduction. Symmetries are on, so the solver stores one
**              position per symmetry class, exactly like Py.
**
************************************************************************/

#include "gamesman.h"

CONST_STRING kAuthorName = "Manlin Zhang, Lachlan Watts-Tobin, Samantha Weiss (GamesmanPy); Kai Chen (C port)";
CONST_STRING kGameName = "Bug";
CONST_STRING kDBName = "bug";

/* 3^19 * 2 */
POSITION gNumberOfPositions = 2324522934ULL;
POSITION gInitialPosition = 1; /* empty board, player 1 to move */

BOOLEAN kPartizan = TRUE;
BOOLEAN kTieIsPossible = FALSE;
BOOLEAN kLoopy = FALSE;
BOOLEAN kSupportsSymmetries = TRUE;

POSITION kBadPosition = -1;
BOOLEAN kDebugDetermineValue = FALSE;

BOOLEAN kGameSpecificMenu = TRUE;
BOOLEAN kDebugMenu = FALSE;

CONST_STRING kHelpGraphicInterface = "";

CONST_STRING kHelpTextInterface =
"Cells are named by row and column (row 1 at the top, column 1 at the left\n\
of each row), as shown next to the board. Type the cell you place on, then\n\
the cells your bugs grow onto, in order, separated by spaces (e.g. '33' or\n\
'33 34 24'). Type '?' to see the legal moves.";

CONST_STRING kHelpOnYourTurn =
"Place one cell of your colour on an empty cell that does not touch two of\n\
your bugs and does not make a bug larger than the largest bug on the board.\n\
While one of your bugs touches an enemy bug of the same shape, it eats it and\n\
grows by one cell into a cell of your choice.";

CONST_STRING kHelpStandardObjective =
"Be the player who cannot place a cell on their turn.";

CONST_STRING kHelpReverseObjective =
"Make your opponent the player who cannot place a cell on their turn.";

CONST_STRING kHelpTieOccursWhen =
"A tie is not possible in this game.";

CONST_STRING kHelpExample = "";

void *gGameSpecificTclInit = NULL;
void SetTclCGameSpecificOptions(int theOptions[]) { (void)theOptions; }

/*********** Board geometry ***********/

#define N 19
#define FULL ((1u << N) - 1)
#define NUM_SYMS 12
#define MAX_TILES 6

typedef unsigned int Mask;

static const int kRows[5] = {3, 4, 5, 4, 3};
static int gCoordX[N], gCoordY[N];
static int gIndex[5][5];          /* axial (x, y) -> cell, -1 if off board */
static Mask gNbr[N];
static int gSymPerm[NUM_SYMS][N];
static int gInvPerm[NUM_SYMS][N];
static Mask gSymLo[NUM_SYMS][1024], gSymHi[NUM_SYMS][512];
static POSITION gPow3[N];
static char gLabels[N][3];

static int gVariant = 1; /* 1 = regular, 2 = reversed */

static void Rot(int *x, int *y) { int nx = -*y, ny = *x + *y; *x = nx; *y = ny; }
static void Refl(int *x, int *y) { int t = *x; *x = *y; *y = t; }

/* The Py TRANSFORMS, in order: index = mirror * 6 + rotations. */
static void Transform(int t, int *x, int *y) {
    if (t >= 6) Refl(x, y);
    for (int r = 0; r < t % 6; r++) Rot(x, y);
}

static Mask Permute(const Mask lo[1024], const Mask hi[512], Mask m) {
    return lo[m & 1023] | hi[m >> 10];
}

static Mask ApplySym(int t, Mask m) { return Permute(gSymLo[t], gSymHi[t], m); }

static Mask Unmap(int t, Mask m) {
    Mask r = 0;
    while (m) {
        int c = __builtin_ctz(m);
        r |= 1u << gInvPerm[t][c];
        m &= m - 1;
    }
    return r;
}

static void InitGeometry(void) {
    int i = 0;
    for (int x = 0; x < 5; x++) for (int y = 0; y < 5; y++) gIndex[x][y] = -1;
    for (int y = 0; y < 5; y++) {
        int x0 = (2 - y > 0) ? 2 - y : 0;
        for (int k = 0; k < kRows[y]; k++) {
            gCoordX[i] = x0 + k;
            gCoordY[i] = y;
            gIndex[x0 + k][y] = i;
            snprintf(gLabels[i], 3, "%d%d", y + 1, k + 1);
            i++;
        }
    }
    static const int dirs[6][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, -1}, {-1, 1}};
    for (i = 0; i < N; i++) {
        gNbr[i] = 0;
        for (int d = 0; d < 6; d++) {
            int x = gCoordX[i] + dirs[d][0], y = gCoordY[i] + dirs[d][1];
            if (x >= 0 && x < 5 && y >= 0 && y < 5 && gIndex[x][y] >= 0) gNbr[i] |= 1u << gIndex[x][y];
        }
    }
    for (int t = 0; t < NUM_SYMS; t++) {
        for (i = 0; i < N; i++) {
            int x = gCoordX[i] - 2, y = gCoordY[i] - 2;
            Transform(t, &x, &y);
            gSymPerm[t][i] = gIndex[x + 2][y + 2];
        }
        for (i = 0; i < N; i++) gInvPerm[t][gSymPerm[t][i]] = i;
        for (Mask m = 0; m < 1024; m++) {
            Mask v = 0;
            for (int b = 0; b < 10; b++) if (m >> b & 1) v |= 1u << gSymPerm[t][b];
            gSymLo[t][m] = v;
        }
        for (Mask m = 0; m < 512; m++) {
            Mask v = 0;
            for (int b = 0; b < 9; b++) if (m >> b & 1) v |= 1u << gSymPerm[t][b + 10];
            gSymHi[t][m] = v;
        }
    }
    gPow3[0] = 1;
    for (i = 1; i < N; i++) gPow3[i] = gPow3[i - 1] * 3;
}

/* Standard orientation: the smallest (player 1 mask, player 2 mask, t). */
static int Canonical(Mask w, Mask b, Mask *cw, Mask *cb) {
    int best = 0;
    Mask bw = ApplySym(0, w), bb = ApplySym(0, b);
    for (int t = 1; t < NUM_SYMS; t++) {
        Mask tw = ApplySym(t, w), tb = ApplySym(t, b);
        if (tw < bw || (tw == bw && tb < bb)) { bw = tw; bb = tb; best = t; }
    }
    *cw = bw; *cb = bb;
    return best;
}

/*********** Position encoding ***********/

/* Base-3 digits are converted 10 cells (low) and 9 cells (high) at a time
   through lookup tables. */
#define LO_CELLS 10
#define POW3_LO 59049 /* 3^10 */
static Mask gDecW[POW3_LO], gDecB[POW3_LO];
static POSITION gEncLo[1 << LO_CELLS], gEncHi[1 << (N - LO_CELLS)];

static void InitCodec(void) {
    for (int v = 0; v < POW3_LO; v++) {
        int x = v;
        Mask w = 0, b = 0;
        for (int i = 0; i < LO_CELLS; i++) {
            int d = x % 3;
            x /= 3;
            if (d == 1) w |= 1u << i;
            else if (d == 2) b |= 1u << i;
        }
        gDecW[v] = w;
        gDecB[v] = b;
    }
    for (Mask m = 0; m < (1u << LO_CELLS); m++) {
        POSITION v = 0;
        for (int i = 0; i < LO_CELLS; i++) if (m >> i & 1) v += gPow3[i];
        gEncLo[m] = v;
    }
    for (Mask m = 0; m < (1u << (N - LO_CELLS)); m++) {
        POSITION v = 0;
        for (int i = 0; i < N - LO_CELLS; i++) if (m >> i & 1) v += gPow3[i + LO_CELLS];
        gEncHi[m] = v;
    }
}

static void Decode(POSITION p, int *player, Mask *w, Mask *b) {
    *player = (p & 1) ? 1 : 2;
    p >>= 1;
    unsigned int lo = (unsigned int)(p % POW3_LO), hi = (unsigned int)(p / POW3_LO);
    *w = gDecW[lo] | (gDecW[hi] << LO_CELLS);
    *b = gDecB[lo] | (gDecB[hi] << LO_CELLS);
}

static POSITION Encode(int player, Mask w, Mask b) {
    POSITION v = gEncLo[w & 1023] + gEncHi[w >> LO_CELLS] + 2 * (gEncLo[b & 1023] + gEncHi[b >> LO_CELLS]);
    return v * 2 + (player == 1 ? 1 : 0);
}

/*********** Bugs and shapes ***********/

static Mask Around(Mask m) {
    Mask r = 0, x = m;
    while (x) { r |= gNbr[__builtin_ctz(x)]; x &= x - 1; }
    return r & ~m;
}

/* Connected groups ordered by lowest cell. */
static int BugsOf(Mask m, Mask out[N]) {
    int n = 0;
    while (m) {
        Mask comp = m & (~m + 1), frontier = comp;
        while (frontier) {
            Mask nw = Around(frontier) & m & ~comp;
            comp |= nw;
            frontier = nw;
        }
        out[n++] = comp;
        m &= ~comp;
    }
    return n;
}

/* Canonical shape (translation, rotation and reflection invariant), as in
   the Py shape_of(): the smallest sorted, translated point list over the
   12 transforms about the origin. Cached per mask. */
typedef struct { unsigned char n; unsigned short pts[N]; } Shape;
static int *gShapeId = NULL;      /* mask -> id + 1, 0 = not computed */
static Shape *gShapes = NULL;
static int gNumShapes = 0, gShapeCap = 0;

static int CmpUShort(const void *a, const void *b) {
    return (int)*(const unsigned short *)a - (int)*(const unsigned short *)b;
}

static int ShapeOf(Mask m) {
    if (gShapeId[m]) return gShapeId[m] - 1;
    Shape best, cand;
    int have = 0;
    for (int t = 0; t < NUM_SYMS; t++) {
        int xs[N], ys[N], k = 0;
        for (Mask x = m; x; x &= x - 1) {
            int c = __builtin_ctz(x);
            int px = gCoordX[c], py = gCoordY[c];
            Transform(t, &px, &py);
            xs[k] = px; ys[k] = py; k++;
        }
        /* encode as (x, y) -> x * 64 + y, lexicographic on (x, y) */
        unsigned short enc[N];
        for (int i = 0; i < k; i++) enc[i] = (unsigned short)((xs[i] + 32) * 64 + (ys[i] + 32));
        qsort(enc, k, sizeof(unsigned short), CmpUShort);
        int ox = enc[0] / 64, oy = enc[0] % 64;
        cand.n = (unsigned char)k;
        for (int i = 0; i < k; i++) {
            int x = enc[i] / 64 - ox, y = enc[i] % 64 - oy;
            cand.pts[i] = (unsigned short)(x * 64 + (y + 32));
        }
        if (!have || memcmp(cand.pts, best.pts, k * sizeof(unsigned short)) < 0) { best = cand; have = 1; }
    }
    int id = -1;
    for (int i = 0; i < gNumShapes; i++) {
        if (gShapes[i].n == best.n && memcmp(gShapes[i].pts, best.pts, best.n * sizeof(unsigned short)) == 0) { id = i; break; }
    }
    if (id < 0) {
        if (gNumShapes == gShapeCap) {
            gShapeCap = gShapeCap ? gShapeCap * 2 : 256;
            gShapes = (Shape *)realloc(gShapes, sizeof(Shape) * gShapeCap);
        }
        gShapes[gNumShapes] = best;
        id = gNumShapes++;
    }
    gShapeId[m] = id + 1;
    return id;
}

/* Cells the player may place on (Py placements()). */
static int Placements(Mask own, Mask opp, int out[N]) {
    Mask ownBugs[N], oppBugs[N];
    int no = BugsOf(own, ownBugs), np = BugsOf(opp, oppBugs);
    int maxsize = 0;
    for (int i = 0; i < no; i++) { int s = __builtin_popcount(ownBugs[i]); if (s > maxsize) maxsize = s; }
    for (int i = 0; i < np; i++) { int s = __builtin_popcount(oppBugs[i]); if (s > maxsize) maxsize = s; }
    Mask empty = FULL & ~(own | opp);
    int n = 0;
    for (int c = 0; c < N; c++) {
        if (!(empty >> c & 1)) continue;
        int touching = 0, first = -1;
        for (int i = 0; i < no; i++) {
            if (gNbr[c] & ownBugs[i]) { if (first < 0) first = i; touching++; }
        }
        if (touching > 1) continue;
        if (touching && __builtin_popcount(ownBugs[first]) >= maxsize) continue;
        out[n++] = c;
    }
    return n;
}

/* The bug that eats next under the fixed order (Py next_eater()).
   Returns FALSE if none; otherwise the removed enemy cells and growth cells. */
static BOOLEAN NextEater(Mask own, Mask opp, Mask *removedOut, Mask *spotsOut) {
    Mask ownBugs[N], oppBugs[N];
    int no = BugsOf(own, ownBugs), np = -1;
    for (int i = 0; i < no; i++) {
        Mask g = ownBugs[i];
        Mask nearM = Around(g) & opp;
        if (!nearM) continue;
        if (np < 0) np = BugsOf(opp, oppBugs);
        int size = __builtin_popcount(g), shape = -1;
        Mask removed = 0;
        for (int j = 0; j < np; j++) {
            Mask e = oppBugs[j];
            if ((e & nearM) && __builtin_popcount(e) == size) {
                if (shape < 0) shape = ShapeOf(g);
                if (ShapeOf(e) == shape) removed |= e;
            }
        }
        if (!removed) continue;
        Mask empty = (FULL & ~(own | opp)) | removed;
        Mask others = own & ~g;
        Mask spots = 0;
        for (Mask cand = Around(g) & empty; cand; cand &= cand - 1) {
            int c = __builtin_ctz(cand);
            if (!(gNbr[c] & others)) spots |= 1u << c;
        }
        if (spots) { *removedOut = removed; *spotsOut = spots; return TRUE; }
    }
    return FALSE;
}

/*********** Move generation ***********/

/* Move encoding: bit 30 = player 2, tiles (cell + 1, 1-19) in 5-bit fields
   from the low bits, in order; at most MAX_TILES tiles. */
#define MOVE_PLAYER(m) (((m) >> 30) & 1 ? 2 : 1)
static int MoveTiles(MOVE m, int tiles[MAX_TILES]) {
    int n = 0;
    for (int k = 0; k < MAX_TILES; k++) {
        int t = (m >> (5 * k)) & 31;
        if (!t) break;
        tiles[n++] = t - 1;
    }
    return n;
}
static MOVE MakeMove(int player, const int *tiles, int n) {
    MOVE m = (player == 2) ? (1 << 30) : 0;
    for (int k = 0; k < n; k++) m |= (MOVE)(tiles[k] + 1) << (5 * k);
    return m;
}

typedef struct { Mask own, opp; int n; int tiles[N]; } End;
typedef struct { End *e; int n, cap; } EndList;

static void PushEnd(EndList *L, Mask own, Mask opp, const int *tiles, int n) {
    if (L->n == L->cap) {
        L->cap = L->cap ? L->cap * 2 : 64;
        L->e = (End *)realloc(L->e, sizeof(End) * L->cap);
    }
    End *x = &L->e[L->n++];
    x->own = own; x->opp = opp; x->n = n;
    memcpy(x->tiles, tiles, sizeof(int) * n);
}

/* Py resolve(): play out the eating chain, branching on growth cells. */
static void Resolve(Mask own, Mask opp, int *tiles, int n, EndList *out) {
    Mask removed, spots;
    if (!NextEater(own, opp, &removed, &spots)) { PushEnd(out, own, opp, tiles, n); return; }
    Mask opp2 = opp & ~removed;
    for (; spots; spots &= spots - 1) {
        int c = __builtin_ctz(spots);
        tiles[n] = c;
        Resolve(own | (1u << c), opp2, tiles, n + 1, out);
    }
}

typedef struct { MOVE move; POSITION child; } MoveChild;

/* Py _expand(): moves and children of a position, in the Py order, with
   moves that end in the same board as an earlier one dropped. */
static int Expand(POSITION position, MoveChild **out) {
    static EndList ends = {NULL, 0, 0};
    static MoveChild *buf = NULL;
    static int bufCap = 0;
    int player; Mask w, b, cw, cb;
    Decode(position, &player, &w, &b);
    int t = Canonical(w, b, &cw, &cb);
    Mask own = (player == 1) ? cw : cb, opp = (player == 1) ? cb : cw;
    int place[N], np = Placements(own, opp, place);
    ends.n = 0;
    int tiles[N];
    for (int i = 0; i < np; i++) {
        tiles[0] = place[i];
        Resolve(own | (1u << place[i]), opp, tiles, 1, &ends);
    }
    if (bufCap < ends.n) {
        bufCap = ends.n * 2;
        buf = (MoveChild *)realloc(buf, sizeof(MoveChild) * bufCap);
    }
    int n = 0;
    for (int i = 0; i < ends.n; i++) {
        End *e = &ends.e[i];
        Mask o = Unmap(t, e->own), p = Unmap(t, e->opp);
        POSITION child = (player == 1) ? Encode(2, o, p) : Encode(1, p, o);
        BOOLEAN dup = FALSE;
        for (int j = 0; j < n; j++) if (buf[j].child == child) { dup = TRUE; break; }
        if (dup) continue;
        if (e->n > MAX_TILES) {
            fprintf(stderr, "Bug: a move with %d tiles does not fit in a MOVE\n", e->n);
            ExitStageRight();
        }
        int mt[MAX_TILES];
        for (int k = 0; k < e->n; k++) mt[k] = gInvPerm[t][e->tiles[k]];
        buf[n].move = MakeMove(player, mt, e->n);
        buf[n].child = child;
        n++;
    }
    *out = buf;
    return n;
}

/*********** Core functions ***********/

MULTIPARTEDGELIST *GenerateMultipartMoveEdges(POSITION position, MOVELIST *moveList, POSITIONLIST *positionList);
POSITION GetCanonicalPosition(POSITION position);

void InitializeGame(void) {
    InitGeometry();
    InitCodec();
    if (gShapeId == NULL) gShapeId = (int *)SafeCalloc(1u << N, sizeof(int));
    gCanonicalPosition = GetCanonicalPosition;
    gSymmetries = TRUE;
    gPositionToStringFunPtr = NULL;
    gGenerateMultipartMoveEdgesFunPtr = &GenerateMultipartMoveEdges;
    gInitialPosition = Encode(1, 0, 0);
}

MOVELIST *GenerateMoves(POSITION position) {
    MoveChild *mc;
    int n = Expand(position, &mc);
    MOVELIST *moves = NULL;
    for (int i = n - 1; i >= 0; i--) moves = CreateMovelistNode(mc[i].move, moves);
    return moves;
}

static void ReplayPartial(POSITION position, const int *tiles, int n, int *player, Mask *w, Mask *b);

/* Apply a move tile by tile (Py _replay); returns the child. */
POSITION DoMove(POSITION position, MOVE move) {
    int tiles[MAX_TILES], player;
    int n = MoveTiles(move, tiles);
    Mask w, b;
    ReplayPartial(position, tiles, n, &player, &w, &b);
    return Encode(player == 1 ? 2 : 1, w, b);
}

/* A player who cannot place wins (regular) or loses (reversed). */
VALUE Primitive(POSITION position) {
    int player; Mask w, b, cw, cb;
    Decode(position, &player, &w, &b);
    Canonical(w, b, &cw, &cb);
    int place[N];
    Mask own = (player == 1) ? cw : cb, opp = (player == 1) ? cb : cw;
    if (Placements(own, opp, place) == 0) return (gVariant == 2) ? lose : win;
    return undecided;
}

/* The Py hash_ext(): the standard orientation. */
POSITION GetCanonicalPosition(POSITION position) {
    int player; Mask w, b, cw, cb;
    Decode(position, &player, &w, &b);
    Canonical(w, b, &cw, &cb);
    return Encode(player, cw, cb);
}

/*********** Mid-turn states (for part-moves) ***********/

/* Replays the first n tiles of a move from position; returns the mid-turn
   board, with each eater's victims removed together with the tile that
   triggers it (Py _replay(partial=True)). */
static void ReplayPartial(POSITION position, const int *tiles, int n, int *player, Mask *w, Mask *b) {
    Mask cw, cb;
    Decode(position, player, w, b);
    int t = Canonical(*w, *b, &cw, &cb);
    Mask own = (*player == 1) ? cw : cb, opp = (*player == 1) ? cb : cw;
    for (int k = 0; k < n; k++) {
        own |= 1u << gSymPerm[t][tiles[k]];
        Mask removed, spots;
        if (NextEater(own, opp, &removed, &spots)) opp &= ~removed;
    }
    Mask o = Unmap(t, own), p = Unmap(t, opp);
    if (*player == 1) { *w = o; *b = p; } else { *w = p; *b = o; }
}

/* Mid-turn states are only drawn, never solved: they are encoded above
   gNumberOfPositions as the board with the mover's turn bit. */
#define MID_BASE gNumberOfPositions

MULTIPARTEDGELIST *GenerateMultipartMoveEdges(POSITION position, MOVELIST *moveList, POSITIONLIST *positionList) {
    (void)positionList;
    MULTIPARTEDGELIST *edges = NULL;
    /* Edges of the tile-prefix tree, one per distinct (prefix, next tile). */
    typedef struct { int n; int tiles[MAX_TILES]; } Prefix;
    Prefix *seen = NULL;
    int nseen = 0, cap = 0;
    for (MOVELIST *m = moveList; m; m = m->next) {
        int tiles[MAX_TILES];
        int n = MoveTiles(m->move, tiles);
        if (n < 2) continue; /* single-tile moves are plain moves */
        int player = MOVE_PLAYER(m->move);
        for (int k = 1; k <= n; k++) {
            BOOLEAN dup = FALSE;
            for (int s = 0; s < nseen && !dup; s++) {
                if (seen[s].n == k && memcmp(seen[s].tiles, tiles, sizeof(int) * k) == 0) dup = TRUE;
            }
            if (dup) continue;
            if (nseen == cap) { cap = cap ? cap * 2 : 32; seen = (Prefix *)realloc(seen, sizeof(Prefix) * cap); }
            seen[nseen].n = k;
            memcpy(seen[nseen].tiles, tiles, sizeof(int) * k);
            nseen++;
            POSITION from = NULL_POSITION, to = NULL_POSITION;
            int pl; Mask w, b;
            if (k > 1) {
                ReplayPartial(position, tiles, k - 1, &pl, &w, &b);
                from = MID_BASE + Encode(pl, w, b);
            }
            if (k < n) {
                ReplayPartial(position, tiles, k, &pl, &w, &b);
                to = MID_BASE + Encode(pl, w, b);
            }
            MOVE part = MakeMove(player, &tiles[k - 1], 1);
            edges = CreateMultipartEdgeListNode(from, to, part, (k == n) ? m->move : 0, edges);
        }
    }
    free(seen);
    return edges;
}

/*********** Text interface ***********/

void PrintPosition(POSITION position, STRING playerName, BOOLEAN usersTurn) {
    int player; Mask w, b;
    Decode(position, &player, &w, &b);
    printf("\n");
    int i = 0;
    for (int r = 0; r < 5; r++) {
        int pad = (5 - kRows[r]) * 2;
        printf("    %*s", pad, "");
        for (int k = 0; k < kRows[r]; k++, i++) {
            char c = (w >> i & 1) ? 'W' : (b >> i & 1) ? 'B' : '.';
            printf(" %c  ", c);
        }
        printf("%*s      %*s", pad, "", pad, "");
        for (int k = 0; k < kRows[r]; k++) printf(" %d%d ", r + 1, k + 1);
        printf("\n");
    }
    printf("\n  W = player 1 (White), B = player 2 (Black).\n");
    printf("  %s's turn (%s).  %s\n\n", playerName, player == 1 ? "White" : "Black",
           GetPrediction(position, playerName, usersTurn));
}

static int gTextPlayer = 1;

USERINPUT GetAndPrintPlayersMove(POSITION position, MOVE *move, STRING playerName) {
    USERINPUT ret;
    gTextPlayer = (position & 1) ? 1 : 2;
    do {
        printf("%8s's move [(undo)/<cell> <cell> ..., e.g. 33 or 33 34 24] : ", playerName);
        ret = HandleDefaultTextInput(position, move, playerName);
        if (ret != Continue) return ret;
    } while (TRUE);
    return Continue;
}

static int CellFromLabel(char r, char c) {
    if (r < '1' || r > '5') return -1;
    int row = r - '1';
    if (c < '1' || c > '0' + kRows[row]) return -1;
    int i = 0;
    for (int k = 0; k < row; k++) i += kRows[k];
    return i + (c - '1');
}

/* Parses "33 34 24" (spaces optional) into cells. */
static int ParseCells(STRING input, int tiles[MAX_TILES]) {
    int n = 0;
    for (const char *s = input; *s;) {
        if (*s == ' ') { s++; continue; }
        if (!s[1] || n == MAX_TILES) return -1;
        int c = CellFromLabel(s[0], s[1]);
        if (c < 0) return -1;
        tiles[n++] = c;
        s += 2;
    }
    return n;
}

BOOLEAN ValidTextInput(STRING input) {
    int tiles[MAX_TILES];
    return ParseCells(input, tiles) > 0;
}

/* The player to move is recorded by GetAndPrintPlayersMove(). */
MOVE ConvertTextInputToMove(STRING input) {
    int tiles[MAX_TILES];
    int n = ParseCells(input, tiles);
    return MakeMove(gTextPlayer, tiles, n);
}

/* The Py move number: player digit then two-digit tile numbers. */
void MoveToString(MOVE move, char *moveStringBuffer) {
    int tiles[MAX_TILES];
    int n = MoveTiles(move, tiles);
    int len = snprintf(moveStringBuffer, MAX_MOVE_STRING_LENGTH, "%d", MOVE_PLAYER(move));
    for (int k = 0; k < n; k++) len += snprintf(moveStringBuffer + len, MAX_MOVE_STRING_LENGTH - len, "%02d", tiles[k] + 1);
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
}

void GameSpecificMenu(void) {
    char c;
    do {
        printf("\n\t----- Game-specific options for %s -----\n\n", kGameName);
        printf("\tCurrent variant: %s\n\n", gVariant == 2 ? "reversed" : "regular");
        printf("\t1)\tregular  (the player who cannot place wins)\n");
        printf("\t2)\treversed (the player who cannot place loses)\n");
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

/* "<player>_<19 cells>", cells 'w' (player 1), 'b' (player 2), '-'. Same
   as the Py AUTOGUI string. Mid-turn states (above gNumberOfPositions)
   show the board after the tiles chosen so far. */
void PositionToAutoGUIString(POSITION position, char *autoguiPositionStringBuffer) {
    int player; Mask w, b;
    if (position >= MID_BASE) position -= MID_BASE;
    Decode(position, &player, &w, &b);
    char board[N + 1];
    for (int i = 0; i < N; i++) board[i] = (w >> i & 1) ? 'w' : (b >> i & 1) ? 'b' : '-';
    board[N] = '\0';
    AutoGUIMakePositionString(player, board, autoguiPositionStringBuffer);
}

POSITION StringToPosition(char *positionString) {
    int turn;
    char *board;
    if (!ParseStandardOnelinePositionString(positionString, &turn, &board)) return NULL_POSITION;
    if (strlen(board) != N) return NULL_POSITION;
    Mask w = 0, b = 0;
    for (int i = 0; i < N; i++) {
        if (board[i] == 'w') w |= 1u << i;
        else if (board[i] == 'b') b |= 1u << i;
        else if (board[i] != '-') return NULL_POSITION;
    }
    return Encode(turn, w, b);
}

/* Py move_to_string(AUTOGUI) of a half-move: a circle on the tile. A full
   move of one tile is shown the same way; longer moves are made through
   their part-moves and have no single button. */
void MoveToAutoGUIString(POSITION position, MOVE move, char *autoguiMoveStringBuffer) {
    (void)position;
    int tiles[MAX_TILES];
    int n = MoveTiles(move, tiles);
    if (n == 1) {
        AutoGUIMakeMoveButtonStringA('-', (unsigned int)tiles[0], '-', autoguiMoveStringBuffer);
    } else {
        autoguiMoveStringBuffer[0] = '\0';
    }
}
