/************************************************************************
**
** NAME:        mfjords.c
**
** DESCRIPTION: Fjords (second phase)
**
** AUTHOR:      GamesmanPy version by Rikhil Kokal and Blue-Tides;
**              C port by Kai Chen
**
** DATE:        2026-11-28
**
** RULES:       The second phase of Fjords (Grail Games), as modelled by
**              GamesmanPy. A board of 25 vertices on a triangular grid
**              (5 rows of 5) starts with a few Blue and Red vertices
**              already coloured. On your turn, colour any uncoloured
**              vertex next to a vertex of your own colour. Blue moves
**              first. A player with no legal move loses.
**
** NOTES:       This module mirrors the GamesmanPy implementation
**              (games/src/games/fjords.py on the fjords-gui branch). It
**              has the same 52 boards, as options 1-52: "regular",
**              "board2" and "random1".."random50". The boards, which the
**              Py version builds by hand or with a seeded generator, are
**              embedded below as tables generated from the Py code. The
**              AutoGUI position and move strings are byte-identical to
**              the Py version.
**
**              Moves follow Fjords.generate_moves(): a vertex may be
**              coloured if it is in the neighbour list of a vertex of the
**              mover's colour. All boards have symmetric neighbour lists
**              except "board2", where vertex 8 lists 9 but 9 does not
**              list 8; as in the Py game, 9 can be coloured from 8 but
**              not 8 from 9.
**
**              The game is solved with tiers: tier k holds the positions
**              with k of the 17 initially uncoloured vertices coloured
**              (ceil(k/2) of them Blue). Vertices are numbered 0-24 row
**              by row; even rows are shifted half a step to the right.
**
************************************************************************/

#include "gamesman.h"

CONST_STRING kAuthorName = "Rikhil Kokal, Blue-Tides (GamesmanPy); Kai Chen (C port)";
CONST_STRING kGameName = "Fjords";
CONST_STRING kDBName = "fjords";

POSITION gNumberOfPositions = 0;
POSITION gInitialPosition = 0;

BOOLEAN kPartizan = TRUE;
BOOLEAN kTieIsPossible = FALSE;
BOOLEAN kLoopy = FALSE;
BOOLEAN kSupportsSymmetries = FALSE;

POSITION kBadPosition = -1;
BOOLEAN kDebugDetermineValue = FALSE;

BOOLEAN kGameSpecificMenu = TRUE;
BOOLEAN kDebugMenu = FALSE;

CONST_STRING kHelpGraphicInterface = "";

CONST_STRING kHelpTextInterface =
"Type the number of the vertex you want to colour (0-24), as shown in the\n\
numbered grid next to the board.";

CONST_STRING kHelpOnYourTurn =
"Colour an uncoloured vertex that is joined by an edge to a vertex of your\n\
colour.";

CONST_STRING kHelpStandardObjective =
"Be the last player able to colour a vertex: a player with no legal move loses.";

CONST_STRING kHelpReverseObjective =
"Be the first player unable to colour a vertex.";

CONST_STRING kHelpTieOccursWhen =
"A tie is not possible in this game.";

CONST_STRING kHelpExample = "";

void *gGameSpecificTclInit = NULL;
void SetTclCGameSpecificOptions(int theOptions[]) { (void)theOptions; }

/*********** Boards ***********/

#define NV 25
#define WIDTH 5
#define UNCOLORED 0
#define BLUE 1
#define RED 2

/* Generated from the GamesmanPy Fjords boards (games/src/games/fjords.py). */
static const struct { const char *name; const char *colors; unsigned int adj[25]; } kBoards[52] = {
    {"regular", "--R---B-BB---R--R-----BR-", {0x0000060, 0x0000004, 0x000018a, 0x0000314, 0x0000008, 0x0000001, 0x0000c01, 0x0001904, 0x000208c, 0x0006008, 0x0018840, 0x00114c0, 0x0002880, 0x0001300, 0x0000200, 0x0100400, 0x0320c00, 0x0450000, 0x00a0000, 0x0840000, 0x0218000, 0x0510000, 0x0220000, 0x1080000, 0x0800000}},
    {"board2", "-BR-------B---R--BRB---R-", {0x0000040, 0x0000004, 0x000018a, 0x0000314, 0x0000008, 0x0000040, 0x00000a1, 0x0001144, 0x000328c, 0x0002008, 0x0010800, 0x0021400, 0x0020980, 0x0044300, 0x0082000, 0x0100000, 0x0300400, 0x0041800, 0x08a2000, 0x0844000, 0x0018000, 0x0410000, 0x0200000, 0x10c0000, 0x0800000}},
    {"random1", "--B---BBBR-R-R-----R-----", {0x0000040, 0x00000c0, 0x0000080, 0x0000310, 0x0000008, 0x0000440, 0x00004a3, 0x0000046, 0x0001008, 0x0002008, 0x0010860, 0x0031400, 0x0022900, 0x0041200, 0x0080000, 0x0110000, 0x0328c00, 0x0211800, 0x0c82000, 0x1844000, 0x0218000, 0x0530000, 0x0a40000, 0x04c0000, 0x0080000}},
    {"random2", "---R------B---BRR--B--R-B", {0x0000022, 0x00000c5, 0x0000102, 0x0000210, 0x0000008, 0x0000441, 0x0000ca2, 0x0000942, 0x0003284, 0x0006108, 0x0010860, 0x00004c0, 0x0062100, 0x0081300, 0x0000200, 0x0110000, 0x0008400, 0x0601000, 0x0c81000, 0x1042000, 0x0008000, 0x0020000, 0x0860000, 0x0440000, 0x0080000}},
    {"random3", "---B-----BR---R-R----BRB-", {0x0000062, 0x00000c5, 0x0000082, 0x0000200, 0x0000200, 0x0000041, 0x00004a3, 0x0001046, 0x0003000, 0x0004018, 0x0010840, 0x0030400, 0x0020180, 0x0084100, 0x0082200, 0x0100000, 0x0020c00, 0x0651800, 0x0c20000, 0x0806000, 0x0208000, 0x0520000, 0x0260000, 0x10c0000, 0x0800000}},
    {"random4", "-------RR-BB-BR-R--B-----", {0x0000060, 0x0000040, 0x0000180, 0x0000200, 0x0000200, 0x0000441, 0x00000a3, 0x0001944, 0x0002284, 0x0002118, 0x0010820, 0x0010480, 0x0020080, 0x00c4300, 0x0082000, 0x0100000, 0x0200c00, 0x0601000, 0x0402000, 0x1006000, 0x0208000, 0x0530000, 0x0a60000, 0x1400000, 0x0880000}},
    {"random5", "R-R-B-----R--------B-BRB-", {0x0000040, 0x0000080, 0x0000180, 0x0000010, 0x0000208, 0x0000440, 0x0000821, 0x0000106, 0x0003284, 0x0006110, 0x0018020, 0x0021040, 0x0040900, 0x0044300, 0x0002200, 0x0000400, 0x0300400, 0x0640800, 0x04a3000, 0x1040000, 0x0210000, 0x0530000, 0x0a60000, 0x0400000, 0x0080000}},
    {"random6", "RB---B---R---BR-B-R------", {0x0000040, 0x00000c0, 0x0000080, 0x0000300, 0x0000200, 0x0000040, 0x0000c23, 0x0000906, 0x0003288, 0x0006118, 0x0010040, 0x00210c0, 0x0022900, 0x00c5300, 0x0082200, 0x0010000, 0x0328400, 0x0211800, 0x0802000, 0x1806000, 0x0010000, 0x0430000, 0x0200000, 0x00c0000, 0x0080000}},
    {"random7", "B-B-----B-R----R-R---RB--", {0x0000040, 0x0000040, 0x0000180, 0x0000300, 0x0000200, 0x0000440, 0x0000823, 0x0001804, 0x000220c, 0x0002118, 0x0008820, 0x00014c0, 0x0022880, 0x00c1300, 0x0080000, 0x0100400, 0x0020000, 0x0451000, 0x0c22000, 0x1006000, 0x0208000, 0x0100000, 0x0860000, 0x1440000, 0x0880000}},
    {"random8", "-RBBRB----B---R----R-----", {0x0000060, 0x00000c4, 0x0000002, 0x0000200, 0x0000200, 0x0000001, 0x0000c83, 0x0000942, 0x0000080, 0x0004018, 0x0018040, 0x00300c0, 0x0062000, 0x0045000, 0x0082200, 0x0010400, 0x0308c00, 0x0601800, 0x0003000, 0x0804000, 0x0210000, 0x0130000, 0x0820000, 0x1480000, 0x0800000}},
    {"random9", "BB-R-RB---R-----------BR-", {0x0000060, 0x00000c4, 0x000018a, 0x0000304, 0x0000200, 0x0000041, 0x0000c23, 0x0000106, 0x000328c, 0x0006118, 0x0008040, 0x0011040, 0x0000900, 0x00c4300, 0x0002200, 0x0010400, 0x0028800, 0x0450000, 0x04a2000, 0x1042000, 0x0200000, 0x0500000, 0x0a60000, 0x0400000, 0x0080000}},
    {"random10", "------R--RR-----B---B-BBR", {0x0000040, 0x0000040, 0x0000100, 0x0000210, 0x0000008, 0x0000040, 0x00008a3, 0x0001040, 0x0003004, 0x0004008, 0x0000800, 0x0031440, 0x0060980, 0x0044100, 0x0002200, 0x0010000, 0x0128800, 0x0651800, 0x08a3000, 0x1840000, 0x0210000, 0x0520000, 0x0220000, 0x10c0000, 0x0880000}},
    {"random11", "B---RB-B--B--R-R---R-----", {0x0000020, 0x0000004, 0x0000102, 0x0000100, 0x0000200, 0x0000441, 0x0000ca0, 0x0001940, 0x000328c, 0x0004110, 0x0010860, 0x00214c0, 0x0022980, 0x00c5100, 0x0002200, 0x0100000, 0x0100400, 0x0641800, 0x08a2000, 0x1842000, 0x0018000, 0x0420000, 0x0a20000, 0x04c0000, 0x0080000}},
    {"random12", "--RB--B----R--R-B-BR-----", {0x0000040, 0x00000c4, 0x0000082, 0x0000010, 0x0000208, 0x0000400, 0x0000083, 0x0000146, 0x0001280, 0x0006110, 0x0010820, 0x0030400, 0x0062100, 0x0005200, 0x0002200, 0x0100000, 0x0320c00, 0x0251800, 0x0ca1000, 0x1840000, 0x0218000, 0x0530000, 0x0a40000, 0x04c0000, 0x0080000}},
    {"random13", "------RRB----R----B--RBB-", {0x0000020, 0x0000004, 0x000008a, 0x0000314, 0x0000208, 0x0000401, 0x0000400, 0x0001904, 0x0001288, 0x0000118, 0x0010860, 0x0021480, 0x0042980, 0x00c5000, 0x0002000, 0x0100000, 0x0120400, 0x0410800, 0x0483000, 0x0042000, 0x0218000, 0x0500000, 0x0a60000, 0x1400000, 0x0800000}},
    {"random14", "---BR-B---R---R----RB--B-", {0x0000002, 0x00000c5, 0x0000182, 0x0000100, 0x0000200, 0x0000400, 0x0000c82, 0x0000046, 0x000320c, 0x0002110, 0x0018860, 0x0030440, 0x0062100, 0x0041300, 0x0080000, 0x0010400, 0x0308c00, 0x0401800, 0x0083000, 0x0844000, 0x0010000, 0x0410000, 0x0220000, 0x1080000, 0x0800000}},
    {"random15", "------B--R-----RR--BBRB--", {0x0000062, 0x00000c1, 0x0000180, 0x0000200, 0x0000200, 0x0000441, 0x0000ca3, 0x0001846, 0x0000204, 0x0000118, 0x0018060, 0x00310c0, 0x0042880, 0x0085000, 0x0002000, 0x0100400, 0x0300c00, 0x0240800, 0x00a1000, 0x1842000, 0x0218000, 0x0530000, 0x0a00000, 0x0480000, 0x0080000}},
    {"random16", "---BR-BR--R----B--B----R-", {0x0000022, 0x00000c1, 0x0000008, 0x0000114, 0x0000008, 0x0000041, 0x0000ca2, 0x0001042, 0x0002208, 0x0004100, 0x0008840, 0x0021440, 0x0062880, 0x00c1100, 0x0080200, 0x0010400, 0x0228000, 0x0251800, 0x0ca3000, 0x1046000, 0x0200000, 0x0130000, 0x0040000, 0x1040000, 0x0880000}},
    {"random17", "B----B---BR----RR---RB---", {0x0000060, 0x00000c4, 0x000008a, 0x0000214, 0x0000008, 0x0000041, 0x0000ca3, 0x0001946, 0x0003280, 0x0006108, 0x0008040, 0x00110c0, 0x0002980, 0x00c5300, 0x0002200, 0x0100400, 0x0000800, 0x0440000, 0x04a2000, 0x1042000, 0x0008000, 0x0400000, 0x0a60000, 0x0400000, 0x0080000}},
    {"random18", "RR--B-B---R--B----R--B---", {0x0000022, 0x0000045, 0x000010a, 0x0000004, 0x0000200, 0x0000441, 0x0000422, 0x0001900, 0x0000284, 0x0006110, 0x0010060, 0x0031080, 0x0062880, 0x0045200, 0x0082200, 0x0110000, 0x0028c00, 0x0651800, 0x0823000, 0x0004000, 0x0008000, 0x0020000, 0x0020000, 0x1040000, 0x0800000}},
    {"random19", "-B-----R--RB--B----R-R-B-", {0x0000040, 0x0000004, 0x000018a, 0x0000214, 0x0000008, 0x0000400, 0x0000081, 0x0001144, 0x0002284, 0x0000108, 0x0018820, 0x0021400, 0x0022880, 0x0005100, 0x0082000, 0x0010400, 0x0328400, 0x0651800, 0x0020000, 0x0804000, 0x0210000, 0x0130000, 0x0020000, 0x1080000, 0x0800000}},
    {"random20", "B---R-B--RB-----R--B--R--", {0x0000040, 0x00000c4, 0x000018a, 0x0000214, 0x0000208, 0x0000440, 0x0000c23, 0x0001106, 0x0002284, 0x0006118, 0x0000060, 0x0011040, 0x0062880, 0x00c5300, 0x0082200, 0x0100000, 0x0200800, 0x0001000, 0x0083000, 0x0846000, 0x0208000, 0x0110000, 0x0800000, 0x1480000, 0x0800000}},
    {"random21", "--RB--RRBB------R--B-----", {0x0000040, 0x00000c4, 0x000010a, 0x0000304, 0x0000200, 0x0000400, 0x0000c03, 0x0000002, 0x000100c, 0x0006018, 0x0010860, 0x0001440, 0x0020900, 0x00c4200, 0x0082200, 0x0110000, 0x0228400, 0x0051000, 0x08a2000, 0x1046000, 0x0208000, 0x0110000, 0x0800000, 0x0440000, 0x0080000}},
    {"random22", "-R-----B-BRR-RB--B-------", {0x0000040, 0x0000084, 0x000018a, 0x0000214, 0x0000208, 0x0000040, 0x00008a1, 0x0000946, 0x0003084, 0x0002018, 0x0018800, 0x00104c0, 0x0040100, 0x0044300, 0x0002000, 0x0110400, 0x0328c00, 0x0010000, 0x0883000, 0x0840000, 0x0218000, 0x0110000, 0x0800000, 0x14c0000, 0x0800000}},
    {"random23", "-B----R--B-R--B---BR-R---", {0x0000040, 0x0000040, 0x0000100, 0x0000100, 0x0000200, 0x0000400, 0x0000c83, 0x0001940, 0x000028c, 0x0002110, 0x0008060, 0x00210c0, 0x0062880, 0x00c1200, 0x0080000, 0x0010400, 0x0208000, 0x0641800, 0x00a3000, 0x1046000, 0x0200000, 0x0530000, 0x0a20000, 0x0400000, 0x0080000}},
    {"random24", "R----BB-------R-BBRR-----", {0x0000002, 0x0000041, 0x0000008, 0x0000104, 0x0000200, 0x0000040, 0x0000ca2, 0x0000840, 0x0001008, 0x0002010, 0x0008840, 0x00004c0, 0x0062100, 0x00c5200, 0x0082000, 0x0100400, 0x0300000, 0x0601000, 0x0c83000, 0x0846000, 0x0218000, 0x0530000, 0x0a60000, 0x14c0000, 0x0800000}},
    {"random25", "---R--B-BRB-----B-R--R---", {0x0000040, 0x00000c4, 0x000018a, 0x0000014, 0x0000208, 0x0000440, 0x0000823, 0x0000806, 0x0000004, 0x0004010, 0x0018820, 0x00104c0, 0x0040000, 0x0040000, 0x0000200, 0x0110400, 0x0328c00, 0x0650000, 0x0823000, 0x1000000, 0x0218000, 0x0530000, 0x0220000, 0x1040000, 0x0880000}},
    {"random26", "B-----B-R-R--B-R---B--R--", {0x0000062, 0x00000c1, 0x0000100, 0x0000310, 0x0000208, 0x0000041, 0x0000c23, 0x0001902, 0x000208c, 0x0004018, 0x0008840, 0x00304c0, 0x0000080, 0x0084100, 0x0002200, 0x0010400, 0x0108800, 0x0440800, 0x08a0000, 0x1042000, 0x0010000, 0x0400000, 0x0a20000, 0x0440000, 0x0080000}},
    {"random27", "B-----B--RR---R------BB-R", {0x0000060, 0x0000004, 0x0000082, 0x0000210, 0x0000008, 0x0000041, 0x0000821, 0x0001904, 0x0003080, 0x0002008, 0x0018000, 0x00300c0, 0x0062180, 0x0045300, 0x0082000, 0x0010400, 0x0008c00, 0x0401800, 0x0c03000, 0x0804000, 0x0200000, 0x0500000, 0x0a60000, 0x14c0000, 0x0800000}},
    {"random28", "-BBB-----R---------R-RRB-", {0x0000002, 0x00000c5, 0x000010a, 0x0000204, 0x0000200, 0x0000040, 0x00004a2, 0x0000042, 0x0003004, 0x0000018, 0x0018840, 0x0010400, 0x0042100, 0x00c5100, 0x0082000, 0x0110400, 0x0128c00, 0x0250000, 0x0ca3000, 0x1046000, 0x0018000, 0x0420000, 0x0240000, 0x1040000, 0x0880000}},
    {"random29", "R-----B--RR--B-BBR-------", {0x0000042, 0x00000c5, 0x000008a, 0x0000214, 0x0000208, 0x0000040, 0x00008a3, 0x0000046, 0x0003200, 0x0006118, 0x0008800, 0x0001440, 0x0060900, 0x0084300, 0x0082200, 0x0000400, 0x0020000, 0x0651000, 0x08a1000, 0x1046000, 0x0200000, 0x0120000, 0x0020000, 0x0040000, 0x0080000}},
    {"random30", "--RB------------RBRB-RB--", {0x0000060, 0x0000044, 0x000018a, 0x0000204, 0x0000200, 0x0000001, 0x0000483, 0x0001144, 0x0001284, 0x0004118, 0x0018840, 0x0000400, 0x0022180, 0x0045000, 0x0082200, 0x0000400, 0x0220400, 0x0611000, 0x0c82000, 0x0044000, 0x0200000, 0x0130000, 0x0860000, 0x1440000, 0x0800000}},
    {"random31", "B-B--R----R----R---RB-B--", {0x0000040, 0x0000080, 0x0000100, 0x0000100, 0x0000200, 0x0000040, 0x00004a1, 0x0001142, 0x000328c, 0x0002110, 0x0008840, 0x0030400, 0x0062180, 0x0045300, 0x0082000, 0x0000400, 0x0220800, 0x0611800, 0x0483000, 0x1044000, 0x0200000, 0x0530000, 0x0a60000, 0x1400000, 0x0880000}},
    {"random32", "R---B------B-RR------BBR-", {0x0000022, 0x0000085, 0x0000102, 0x0000200, 0x0000200, 0x0000001, 0x0000080, 0x0000842, 0x0003004, 0x0006018, 0x0010000, 0x0031080, 0x0022900, 0x0045300, 0x0082200, 0x0010000, 0x0128c00, 0x0611800, 0x0402000, 0x1004000, 0x0210000, 0x0520000, 0x0a60000, 0x1400000, 0x0880000}},
    {"random33", "-----------B----BR-RRBR-B", {0x0000042, 0x0000005, 0x000010a, 0x0000114, 0x0000008, 0x0000400, 0x0000c81, 0x0001840, 0x000020c, 0x0000100, 0x0018860, 0x00214c0, 0x0022880, 0x00c1000, 0x0080000, 0x0110400, 0x0108400, 0x0641800, 0x08a2000, 0x0846000, 0x0218000, 0x0120000, 0x0020000, 0x10c0000, 0x0800000}},
    {"random34", "---R-R--------BBB---R--RB", {0x0000042, 0x0000085, 0x0000102, 0x0000310, 0x0000008, 0x0000400, 0x0000081, 0x0000142, 0x000208c, 0x0002008, 0x0010820, 0x0021400, 0x0022800, 0x0045300, 0x0002000, 0x0110000, 0x0308400, 0x0641800, 0x04a2000, 0x1040000, 0x0218000, 0x0530000, 0x0260000, 0x1000000, 0x0880000}},
    {"random35", "-RB--------R----R-BB--RB-", {0x0000042, 0x0000045, 0x000018a, 0x0000304, 0x0000200, 0x0000040, 0x00000a3, 0x0000044, 0x000320c, 0x0004118, 0x0010000, 0x0010000, 0x0000100, 0x00c4100, 0x0002200, 0x0110000, 0x0208c00, 0x0640000, 0x08a2000, 0x0842000, 0x0208000, 0x0530000, 0x0a20000, 0x14c0000, 0x0800000}},
    {"random36", "-RB---B--R-----B----RR-B-", {0x0000040, 0x00000c4, 0x000018a, 0x0000204, 0x0000200, 0x0000040, 0x00008a3, 0x0001846, 0x0002004, 0x0006018, 0x0010000, 0x00210c0, 0x0042880, 0x0041300, 0x0080200, 0x0010000, 0x0208400, 0x0040800, 0x0823000, 0x1804000, 0x0200000, 0x0510000, 0x0a00000, 0x04c0000, 0x0080000}},
    {"random37", "-R-----RR-BB----RB-B-----", {0x0000022, 0x00000c5, 0x000018a, 0x0000004, 0x0000200, 0x0000441, 0x00008a2, 0x0000946, 0x0003284, 0x0000110, 0x0018820, 0x00014c0, 0x0040900, 0x00c0100, 0x0080000, 0x0000400, 0x0300400, 0x0240000, 0x0423000, 0x1806000, 0x0010000, 0x0430000, 0x0240000, 0x1080000, 0x0880000}},
    {"random38", "--B-----BRR--RR-B--B-----", {0x0000062, 0x0000085, 0x0000002, 0x0000110, 0x0000008, 0x0000401, 0x0000c01, 0x0000902, 0x0001288, 0x0006100, 0x0018060, 0x00100c0, 0x0022100, 0x0005200, 0x0002200, 0x0100400, 0x0300c00, 0x0201000, 0x0080000, 0x0840000, 0x0018000, 0x0430000, 0x0a00000, 0x1480000, 0x0800000}},
    {"random39", "--RB----B-----R-BR----BR-", {0x0000040, 0x00000c4, 0x0000002, 0x0000310, 0x0000008, 0x0000440, 0x00004a3, 0x0001842, 0x0002208, 0x0004108, 0x0008860, 0x0031480, 0x0022880, 0x00c1100, 0x0080200, 0x0010400, 0x0228800, 0x0011800, 0x0802000, 0x0806000, 0x0200000, 0x0510000, 0x0200000, 0x10c0000, 0x0800000}},
    {"random40", "------B--RB--RB--B---R-R-", {0x0000022, 0x0000001, 0x0000100, 0x0000110, 0x0000008, 0x0000441, 0x0000ca0, 0x0001140, 0x000328c, 0x0004100, 0x0018860, 0x0020440, 0x0022180, 0x00c1100, 0x0000200, 0x0000400, 0x0320400, 0x0651800, 0x0822000, 0x1802000, 0x0210000, 0x0530000, 0x0220000, 0x00c0000, 0x0080000}},
    {"random41", "---B-R-------R-R-B-RB---B", {0x0000022, 0x0000001, 0x0000080, 0x0000100, 0x0000200, 0x0000441, 0x0000ca0, 0x0001844, 0x0002208, 0x0000110, 0x0018060, 0x00210c0, 0x0060880, 0x0084100, 0x0002000, 0x0010400, 0x0008400, 0x0641800, 0x0ca1000, 0x1842000, 0x0200000, 0x0520000, 0x0a60000, 0x04c0000, 0x0080000}},
    {"random42", "BR-----R-----B-R-RB---B--", {0x0000020, 0x00000c4, 0x0000082, 0x0000200, 0x0000200, 0x0000441, 0x00000a2, 0x0000946, 0x0000280, 0x0002118, 0x0010020, 0x0011080, 0x0060800, 0x0084200, 0x0082000, 0x0010000, 0x0228c00, 0x0051000, 0x0821000, 0x1806000, 0x0200000, 0x0510000, 0x0a00000, 0x14c0000, 0x0880000}},
    {"random43", "-RBR---RB-------B-----BR-", {0x0000040, 0x0000044, 0x000008a, 0x0000304, 0x0000200, 0x0000040, 0x0000ca3, 0x0000944, 0x0001288, 0x0000118, 0x0000840, 0x00214c0, 0x0042900, 0x00c1000, 0x0080000, 0x0100000, 0x0120000, 0x0650800, 0x08a3000, 0x1046000, 0x0218000, 0x0520000, 0x0a20000, 0x0440000, 0x0080000}},
    {"random44", "-B-----B--BR--R-B--R---R-", {0x0000040, 0x0000084, 0x000000a, 0x0000314, 0x0000208, 0x0000440, 0x00000a1, 0x0001842, 0x0003208, 0x0000118, 0x0000820, 0x0011480, 0x0062980, 0x0001100, 0x0080000, 0x0010000, 0x0208800, 0x0641000, 0x0ca1000, 0x1044000, 0x0200000, 0x0130000, 0x0860000, 0x0440000, 0x0080000}},
    {"random45", "B--RR-----B---R----B-RB--", {0x0000040, 0x0000044, 0x000018a, 0x0000314, 0x0000208, 0x0000040, 0x00008a3, 0x0001944, 0x000328c, 0x0000118, 0x0008000, 0x00210c0, 0x0042980, 0x0085100, 0x0002000, 0x0010400, 0x0308000, 0x0200800, 0x0481000, 0x1842000, 0x0210000, 0x0130000, 0x0040000, 0x0080000, 0x0080000}},
    {"random46", "-R-BB-R----B-R-R------B--", {0x0000040, 0x0000084, 0x0000082, 0x0000310, 0x0000008, 0x0000400, 0x0000c81, 0x0000146, 0x0002288, 0x0006108, 0x0018060, 0x0021040, 0x0062800, 0x0005300, 0x0002200, 0x0010400, 0x0128400, 0x0451800, 0x0c21000, 0x1800000, 0x0210000, 0x0500000, 0x0260000, 0x10c0000, 0x0880000}},
    {"random47", "--RB--B--BR--------RR---B", {0x0000022, 0x00000c1, 0x0000088, 0x0000004, 0x0000200, 0x0000001, 0x0000c82, 0x0001846, 0x0002000, 0x0006010, 0x0018840, 0x00304c0, 0x0062080, 0x0001300, 0x0000200, 0x0100400, 0x0320c00, 0x0251800, 0x0ca1000, 0x1840000, 0x0218000, 0x0530000, 0x0a40000, 0x04c0000, 0x0080000}},
    {"random48", "--B--------B--B--R--RRR-B", {0x0000060, 0x0000004, 0x0000082, 0x0000300, 0x0000200, 0x0000001, 0x0000c81, 0x0001144, 0x0001288, 0x0006118, 0x0000840, 0x0031440, 0x0062980, 0x00c5200, 0x0002200, 0x0100000, 0x0320800, 0x0011800, 0x0803000, 0x0802000, 0x0018000, 0x0410000, 0x0a00000, 0x14c0000, 0x0800000}},
    {"random49", "---R--RB-B-R----B----BR--", {0x0000022, 0x0000045, 0x0000102, 0x0000200, 0x0000200, 0x0000401, 0x0000882, 0x0001940, 0x0001284, 0x0000118, 0x0000020, 0x00300c0, 0x0062180, 0x0045000, 0x0002000, 0x0100000, 0x0320800, 0x0251800, 0x0823000, 0x1800000, 0x0018000, 0x0430000, 0x0a00000, 0x14c0000, 0x0880000}},
    {"random50", "R-BB------R---R-----BR-B-", {0x0000042, 0x0000045, 0x0000102, 0x0000110, 0x0000008, 0x0000040, 0x0000ca3, 0x0001940, 0x000328c, 0x0004100, 0x0018840, 0x00304c0, 0x0040180, 0x0084100, 0x0002200, 0x0000400, 0x0300c00, 0x0240800, 0x00a1000, 0x1042000, 0x0010000, 0x0430000, 0x0200000, 0x1000000, 0x0880000}},
};

/* Every edge of the full 5x5 grid as (i, j, direction), i < j, in the Py order. */
static const struct { int i, j; char dir; } kEdgeSlots[56] = {
    {0, 1, 'h'}, {0, 5, 'l'}, {0, 6, 'r'}, {1, 2, 'h'}, {1, 6, 'l'}, {1, 7, 'r'},
    {2, 3, 'h'}, {2, 7, 'l'}, {2, 8, 'r'}, {3, 4, 'h'}, {3, 8, 'l'}, {3, 9, 'r'},
    {4, 9, 'l'}, {5, 6, 'h'}, {5, 10, 'r'}, {6, 7, 'h'}, {6, 10, 'l'}, {6, 11, 'r'},
    {7, 8, 'h'}, {7, 11, 'l'}, {7, 12, 'r'}, {8, 9, 'h'}, {8, 12, 'l'}, {8, 13, 'r'},
    {9, 13, 'l'}, {9, 14, 'r'}, {10, 11, 'h'}, {10, 15, 'l'}, {10, 16, 'r'}, {11, 12, 'h'},
    {11, 16, 'l'}, {11, 17, 'r'}, {12, 13, 'h'}, {12, 17, 'l'}, {12, 18, 'r'}, {13, 14, 'h'},
    {13, 18, 'l'}, {13, 19, 'r'}, {14, 19, 'l'}, {15, 16, 'h'}, {15, 20, 'r'}, {16, 17, 'h'},
    {16, 20, 'l'}, {16, 21, 'r'}, {17, 18, 'h'}, {17, 21, 'l'}, {17, 22, 'r'}, {18, 19, 'h'},
    {18, 22, 'l'}, {18, 23, 'r'}, {19, 23, 'l'}, {19, 24, 'r'}, {20, 21, 'h'}, {21, 22, 'h'},
    {22, 23, 'h'}, {23, 24, 'h'},
};

#define NUM_BOARDS ((int)(sizeof(kBoards) / sizeof(kBoards[0])))
#define NUM_SLOTS ((int)(sizeof(kEdgeSlots) / sizeof(kEdgeSlots[0])))

static int gVariant = 1;                 /* option, 1-based index into kBoards */
static int gSeed[NV];                    /* fixed colours of the board */
static unsigned int gAdj[NV];            /* neighbour masks */
static int gNumDigits = 0;               /* initially uncoloured vertices */
static int gDigitVertex[NV];             /* digit -> vertex, row-major order */
static int gVertexDigit[NV];             /* vertex -> digit, or -1 for a seed */
static BOOLEAN gDrawsEdges = FALSE;      /* random boards draw their edges */
static POSITION gChoose[NV + 1][NV + 1];

static void LoadBoard(int option) {
    if (option < 1 || option > NUM_BOARDS) option = 1;
    gVariant = option;
    const char *colors = kBoards[option - 1].colors;
    gNumDigits = 0;
    for (int v = 0; v < NV; v++) {
        gSeed[v] = (colors[v] == 'B') ? BLUE : (colors[v] == 'R') ? RED : UNCOLORED;
        gAdj[v] = kBoards[option - 1].adj[v];
        if (gSeed[v] == UNCOLORED) {
            gVertexDigit[v] = gNumDigits;
            gDigitVertex[gNumDigits++] = v;
        } else {
            gVertexDigit[v] = -1;
        }
    }
    gDrawsEdges = strncmp(kBoards[option - 1].name, "random", 6) == 0;
}

/*********** Tier hashing ***********/

/* Tier k: k digits coloured, ceil(k/2) of them Blue. A tier position is
   rank(coloured set) * C(k, blues) + rank(Blue subset of the coloured set),
   with colex ranks. */
static int BluesInTier(int k) { return (k + 1) / 2; }

static POSITION SubsetRank(unsigned int m) {
    POSITION r = 0;
    int i = 0;
    for (; m; m &= m - 1, i++) r += gChoose[__builtin_ctz(m)][i + 1];
    return r;
}

static unsigned int SubsetUnrank(POSITION r, int k) {
    unsigned int m = 0;
    for (int i = k; i >= 1; i--) {
        int e = i - 1;
        while (gChoose[e + 1][i] <= r) e++;
        r -= gChoose[e][i];
        m |= 1u << e;
    }
    return m;
}

TIERPOSITION numberOfTierPositions(TIER tier) {
    int k = (int)tier;
    return gChoose[gNumDigits][k] * gChoose[k][BluesInTier(k)];
}

/* digits: colour of each digit. */
static POSITION Hash(const int *digits) {
    unsigned int colored = 0, blue = 0;
    int k = 0, j = 0;
    for (int d = 0; d < gNumDigits; d++) {
        if (digits[d] != UNCOLORED) {
            colored |= 1u << d;
            if (digits[d] == BLUE) blue |= 1u << j;
            j++;
            k++;
        }
    }
    TIERPOSITION tp = SubsetRank(colored) * gChoose[k][BluesInTier(k)] + SubsetRank(blue);
    return gHashToWindowPosition(tp, (TIER)k);
}

static int Unhash(POSITION position, int *digits) {
    TIER tier;
    TIERPOSITION tp;
    gUnhashToTierPosition(position, &tp, &tier);
    int k = (int)tier, b = BluesInTier(k);
    POSITION per = gChoose[k][b];
    unsigned int colored = SubsetUnrank(tp / per, k);
    unsigned int blue = SubsetUnrank(tp % per, b);
    int j = 0;
    for (int d = 0; d < gNumDigits; d++) {
        if (colored >> d & 1) {
            digits[d] = (blue >> j & 1) ? BLUE : RED;
            j++;
        } else {
            digits[d] = UNCOLORED;
        }
    }
    return k;
}

static void EffectiveColors(const int *digits, int *colors) {
    for (int v = 0; v < NV; v++) colors[v] = (gSeed[v] != UNCOLORED) ? gSeed[v] : digits[gVertexDigit[v]];
}

/* Fjords.generate_moves(): uncoloured vertices in the neighbour list of a
   vertex of the mover's colour, in increasing order. */
static unsigned int LegalVertices(const int *digits, int k) {
    int colors[NV];
    EffectiveColors(digits, colors);
    int mover = (k % 2 == 0) ? BLUE : RED;
    unsigned int legal = 0;
    for (int v = 0; v < NV; v++) {
        if (colors[v] != mover) continue;
        for (unsigned int n = gAdj[v]; n; n &= n - 1) {
            int u = __builtin_ctz(n);
            if (colors[u] == UNCOLORED) legal |= 1u << u;
        }
    }
    return legal;
}

/*********** Core functions ***********/

TIERLIST *getTierChildren(TIER tier);
STRING tierToString(TIER tier);

void InitializeGame(void) {
    if (gIsInteract) {
        gLoadTierdbArray = FALSE;
    }
    for (int n = 0; n <= NV; n++) {
        for (int k = 0; k <= NV; k++) {
            gChoose[n][k] = (k == 0) ? 1 : (n == 0) ? 0 : gChoose[n - 1][k - 1] + gChoose[n - 1][k];
        }
    }
    LoadBoard(gVariant);
    kSupportsTierGamesman = TRUE;
    kExclusivelyTierGamesman = TRUE;
    gCanonicalPosition = NULL;
    gPositionToStringFunPtr = NULL;
    gTierChildrenFunPtr = &getTierChildren;
    gNumberOfTierPositionsFunPtr = &numberOfTierPositions;
    gTierToStringFunPtr = &tierToString;
    gInitialTier = 0;
    gInitialTierPosition = 0;
    gInitialPosition = 0;
}

MOVELIST *GenerateMoves(POSITION position) {
    int digits[NV];
    int k = Unhash(position, digits);
    unsigned int legal = LegalVertices(digits, k);
    MOVELIST *moves = NULL;
    for (int v = NV - 1; v >= 0; v--) {
        if (legal >> v & 1) moves = CreateMovelistNode(v, moves);
    }
    return moves;
}

POSITION DoMove(POSITION position, MOVE move) {
    int digits[NV];
    int k = Unhash(position, digits);
    digits[gVertexDigit[move]] = (k % 2 == 0) ? BLUE : RED;
    return Hash(digits);
}

/* A player with no legal move loses. */
VALUE Primitive(POSITION position) {
    int digits[NV];
    int k = Unhash(position, digits);
    return LegalVertices(digits, k) ? undecided : lose;
}

POSITION GetCanonicalPosition(POSITION position) {
    return position;
}

TIERLIST *getTierChildren(TIER tier) {
    if ((int)tier < gNumDigits) return CreateTierlistNode(tier + 1, NULL);
    return NULL;
}

STRING tierToString(TIER tier) {
    STRING s = (STRING)SafeMalloc(sizeof(char) * 48);
    snprintf(s, 48, "%d vertices coloured", (int)tier);
    return s;
}

/*********** Text interface ***********/

static int XOf(int v) { int row = v / WIDTH; return 4 * (v % WIDTH) + ((row % 2 == 0) ? 2 : 0); }

/* Draws the board (vertices B, R or .) with its edges, next to the vertex
   numbers. */
void PrintPosition(POSITION position, STRING playerName, BOOLEAN usersTurn) {
    int digits[NV], colors[NV];
    int k = Unhash(position, digits);
    EffectiveColors(digits, colors);
    printf("\n");
    for (int row = 0; row < WIDTH; row++) {
        char line[64], nums[64];
        memset(line, ' ', sizeof line);
        memset(nums, ' ', sizeof nums);
        for (int c = 0; c < WIDTH; c++) {
            int v = row * WIDTH + c, x = XOf(v);
            line[x] = (colors[v] == BLUE) ? 'B' : (colors[v] == RED) ? 'R' : '.';
            if (c + 1 < WIDTH && ((gAdj[v] >> (v + 1)) & 1 || (gAdj[v + 1] >> v) & 1)) {
                line[x + 1] = line[x + 2] = line[x + 3] = '-';
            }
            nums[x] = (char)('0' + v / 10);
            nums[x + 1] = (char)('0' + v % 10);
        }
        line[22] = '\0';
        nums[23] = '\0';
        printf("      %s          %s\n", line, nums);
        if (row + 1 < WIDTH) {
            char between[64];
            memset(between, ' ', sizeof between);
            for (int c = 0; c < WIDTH; c++) {
                int v = row * WIDTH + c;
                for (int c2 = 0; c2 < WIDTH; c2++) {
                    int u = (row + 1) * WIDTH + c2;
                    if (!((gAdj[v] >> u) & 1) && !((gAdj[u] >> v) & 1)) continue;
                    int x1 = XOf(v), x2 = XOf(u);
                    between[(x1 + x2) / 2] = (x2 < x1) ? '/' : '\\';
                }
            }
            between[22] = '\0';
            printf("      %s\n", between);
        }
    }
    printf("\n  B = Blue (player 1), R = Red (player 2), . = uncoloured.\n");
    printf("  %s's turn (%s).  %s\n\n", playerName, (k % 2 == 0) ? "Blue" : "Red",
           GetPrediction(position, playerName, usersTurn));
}

USERINPUT GetAndPrintPlayersMove(POSITION position, MOVE *move, STRING playerName) {
    USERINPUT ret;
    do {
        printf("%8s's move [(undo)/<vertex 0-24>] : ", playerName);
        ret = HandleDefaultTextInput(position, move, playerName);
        if (ret != Continue) return ret;
    } while (TRUE);
    return Continue;
}

BOOLEAN ValidTextInput(STRING input) {
    int n = 0, len = 0;
    for (const char *p = input; *p; p++, len++) {
        if (*p < '0' || *p > '9') return FALSE;
        n = n * 10 + (*p - '0');
    }
    return len > 0 && len <= 2 && n < NV;
}

MOVE ConvertTextInputToMove(STRING input) {
    return atoi(input);
}

/* Same as the Py readable move string: the vertex number. */
void MoveToString(MOVE move, char *moveStringBuffer) {
    snprintf(moveStringBuffer, MAX_MOVE_STRING_LENGTH, "%d", (int)move);
}

void PrintComputersMove(MOVE computersMove, STRING computersName) {
    char moveStringBuffer[MAX_MOVE_STRING_LENGTH];
    MoveToString(computersMove, moveStringBuffer);
    printf("%s's move: %s\n", computersName, moveStringBuffer);
}

void DebugMenu(void) {}

/*********** Variants ***********/

int NumberOfOptions(void) {
    return NUM_BOARDS;
}

int getOption(void) {
    return gVariant;
}

void setOption(int option) {
    LoadBoard(option);
}

void GameSpecificMenu(void) {
    char input[32];
    do {
        printf("\n\t----- Game-specific options for %s -----\n\n", kGameName);
        printf("\tCurrent board: %s (option %d)\n\n", kBoards[gVariant - 1].name, gVariant);
        printf("\tBoards: 1 = regular, 2 = board2, 3-52 = random1-random50.\n");
        printf("\tEnter a board number, or b to go back: ");
        GetMyStr(input, 31);
        if (input[0] == 'b' || input[0] == 'B') return;
        if (input[0] == 'q' || input[0] == 'Q') ExitStageRight();
        int option = atoi(input);
        if (option >= 1 && option <= NUM_BOARDS) {
            setOption(option);
            return;
        }
        printf("\n\tSorry, I don't know that option. Try another.\n");
    } while (TRUE);
}

/*********** Position and move strings ***********/

/* Py AUTOGUI: "<1 Blue / 2 Red to move>_<25 vertices B/R/->". Random boards
   first list the 56 grid edges (h/r/l, '-' if carved away) and show
   uncoloured vertices as 'o'. */
void PositionToAutoGUIString(POSITION position, char *autoguiPositionStringBuffer) {
    int digits[NV], colors[NV];
    int k = Unhash(position, digits);
    EffectiveColors(digits, colors);
    char e[NUM_SLOTS + NV + 1];
    int n = 0;
    if (gDrawsEdges) {
        for (int s = 0; s < NUM_SLOTS; s++) {
            int i = kEdgeSlots[s].i, j = kEdgeSlots[s].j;
            e[n++] = ((gAdj[i] >> j) & 1) ? kEdgeSlots[s].dir : '-';
        }
    }
    for (int v = 0; v < NV; v++) {
        e[n++] = (colors[v] == BLUE) ? 'B' : (colors[v] == RED) ? 'R' : (gDrawsEdges ? 'o' : '-');
    }
    e[n] = '\0';
    AutoGUIMakePositionString((k % 2 == 0) ? 1 : 2, e, autoguiPositionStringBuffer);
}

POSITION StringToPosition(char *positionString) {
    int turn;
    char *e;
    if (!ParseStandardOnelinePositionString(positionString, &turn, &e)) return NULL_POSITION;
    size_t want = (gDrawsEdges ? NUM_SLOTS : 0) + NV;
    if (strlen(e) != want) return NULL_POSITION;
    const char *board = e + (gDrawsEdges ? NUM_SLOTS : 0);
    int digits[NV], k = 0, blues = 0;
    for (int v = 0; v < NV; v++) {
        char c = board[v];
        int color = (c == 'B') ? BLUE : (c == 'R') ? RED : (c == (gDrawsEdges ? 'o' : '-')) ? UNCOLORED : -1;
        if (color < 0) return NULL_POSITION;
        if (gSeed[v] != UNCOLORED) {
            if (color != gSeed[v]) return NULL_POSITION;
            continue;
        }
        digits[gVertexDigit[v]] = color;
        if (color != UNCOLORED) { k++; if (color == BLUE) blues++; }
    }
    if (blues != BluesInTier(k) || turn != ((k % 2 == 0) ? 1 : 2)) return NULL_POSITION;
    gInitializeHashWindow((TIER)k, FALSE);
    return Hash(digits);
}

/* "A_-_<vertex>_x"; on random boards the vertex centres come after the
   56 edge centres. */
void MoveToAutoGUIString(POSITION position, MOVE move, char *autoguiMoveStringBuffer) {
    (void)position;
    AutoGUIMakeMoveButtonStringA('-', (unsigned int)(move + (gDrawsEdges ? NUM_SLOTS : 0)), 'x', autoguiMoveStringBuffer);
}
