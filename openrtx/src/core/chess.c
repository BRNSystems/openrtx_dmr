/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/chess.h"
#include "core/game_random.h"
#include "core/utils.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define UP 16 ///< A rank further.
#define PROMOTIONS 4
#define DRAW_HALFMOVES 100
#define DRAW_TIMES 3
#define HASH_START 2166136261U ///< FNV-1a, 32 bits.
#define HASH_PRIME 16777619U

#define SEARCH_MOVES 900 ///< Moves of all plies of the search together.
#define QUIET_PLIES 5    ///< Captures looked at after the depth.
#define SCORE_MATE 20000
#define SCORE_MAX 30000
#define CENTRE_POINTS 6
#define PAWN_POINTS 5

/*
 * What a move changed and does not tell itself.
 */
struct undo {
    int8_t taken;
    uint8_t castling;
    uint8_t passant;
    uint8_t halfmoves;
};

/*
 * State of a search.
 */
struct search {
    struct chessPosition position;
    const volatile bool *stop;
    size_t used; ///< Moves in use.
    struct chessMove moves[SEARCH_MOVES];
};

static const int8_t knightSteps[] = { 33, 31, 18, 14, -14, -18, -31, -33 };
static const int8_t kingSteps[] = { 1, 16, -1, -16, 17, 15, -15, -17 };

static bool onBoard(const int16_t square)
{
    return (square & ~0x77) == 0;
}

static uint8_t rankOf(const uint8_t square)
{
    return square >> 4;
}

static bool isBlack(const int8_t piece)
{
    return piece < 0;
}

static int8_t pieceOf(const uint8_t kind, const bool black)
{
    return black ? -(int8_t)kind : (int8_t)kind;
}

/*
 * Rules
 */

static bool steps(const struct chessPosition *p, const uint8_t square,
                  const int8_t piece, const int8_t *way, const uint8_t count)
{
    for (uint8_t i = 0; i < count; i++) {
        const int16_t at = square + way[i];
        if (onBoard(at) && (p->board[at] == piece))
            return true;
    }

    return false;
}

/*
 * Whether a side attacks a square.
 */
static bool attacked(const struct chessPosition *p, const uint8_t square,
                     const bool black)
{
    const int8_t pawn = pieceOf(CHESS_PAWN, black);
    const int16_t back = black ? UP : -UP;

    for (int8_t aside = -1; aside <= 1; aside += 2) {
        const int16_t at = square + back + aside;
        if (onBoard(at) && (p->board[at] == pawn))
            return true;
    }

    if (steps(p, square, pieceOf(CHESS_KNIGHT, black), knightSteps,
              ARRAY_SIZE(knightSteps))
        || steps(p, square, pieceOf(CHESS_KING, black), kingSteps,
                 ARRAY_SIZE(kingSteps)))
        return true;

    // Along the lines: the first four ways of a king are those of a rook
    for (uint8_t i = 0; i < ARRAY_SIZE(kingSteps); i++) {
        const uint8_t slider = (i < 4) ? CHESS_ROOK : CHESS_BISHOP;
        int16_t at = square + kingSteps[i];
        while (onBoard(at) && (p->board[at] == CHESS_NONE))
            at += kingSteps[i];
        if (onBoard(at)
            && ((p->board[at] == pieceOf(slider, black))
                || (p->board[at] == pieceOf(CHESS_QUEEN, black))))
            return true;
    }

    return false;
}

static bool inCheck(const struct chessPosition *p, const bool black)
{
    return attacked(p, p->king[black], !black);
}

/*
 * The castling a move from or to a square ends.
 */
static uint8_t castlingLost(const uint8_t square)
{
    switch (square) {
        case CHESS_SQUARE(0, 0):
            return CHESS_WHITE_LONG;
        case CHESS_SQUARE(4, 0):
            return CHESS_WHITE_LONG | CHESS_WHITE_SHORT;
        case CHESS_SQUARE(7, 0):
            return CHESS_WHITE_SHORT;
        case CHESS_SQUARE(0, 7):
            return CHESS_BLACK_LONG;
        case CHESS_SQUARE(4, 7):
            return CHESS_BLACK_LONG | CHESS_BLACK_SHORT;
        case CHESS_SQUARE(7, 7):
            return CHESS_BLACK_SHORT;
        default:
            return 0;
    }
}

static bool isPassant(const struct chessPosition *p,
                      const struct chessMove *move)
{
    return (abs(p->board[move->from]) == CHESS_PAWN)
        && (move->to == p->passant);
}

/*
 * The squares of the rook when a king castles.
 */
static void castlingRook(const struct chessMove *move, uint8_t *from,
                         uint8_t *to)
{
    const bool isShort = move->to > move->from;
    *from = isShort ? (move->to + 1) : (move->to - 2);
    *to = isShort ? (move->to - 1) : (move->to + 1);
}

static struct undo makeMove(struct chessPosition *p,
                            const struct chessMove *move)
{
    const int8_t piece = p->board[move->from];
    const uint8_t kind = abs(piece);
    struct undo undo = { p->board[move->to], p->castling, p->passant,
                         p->halfmoves };

    if (isPassant(p, move)) {
        const uint8_t pawn = move->to + (p->black ? UP : -UP);
        undo.taken = p->board[pawn];
        p->board[pawn] = CHESS_NONE;
    }

    p->board[move->to] = (move->promotion != CHESS_NONE) ?
                             pieceOf(move->promotion, p->black) :
                             piece;
    p->board[move->from] = CHESS_NONE;

    if (kind == CHESS_KING) {
        p->king[p->black] = move->to;
        if (abs(move->to - move->from) == 2) {
            uint8_t from;
            uint8_t to;
            castlingRook(move, &from, &to);
            p->board[to] = p->board[from];
            p->board[from] = CHESS_NONE;
        }
    }

    p->castling &= ~(castlingLost(move->from) | castlingLost(move->to));
    p->passant = CHESS_OFF_BOARD;
    if ((kind == CHESS_PAWN) && (abs(move->to - move->from) == (2 * UP)))
        p->passant = (move->from + move->to) / 2;
    p->halfmoves++;
    if ((kind == CHESS_PAWN) || (undo.taken != CHESS_NONE))
        p->halfmoves = 0;
    p->black = !p->black;
    return undo;
}

static void unmakeMove(struct chessPosition *p, const struct chessMove *move,
                       const struct undo *undo)
{
    p->black = !p->black;
    p->castling = undo->castling;
    p->passant = undo->passant;
    p->halfmoves = undo->halfmoves;

    p->board[move->from] = (move->promotion != CHESS_NONE) ?
                               pieceOf(CHESS_PAWN, p->black) :
                               p->board[move->to];
    p->board[move->to] = undo->taken;
    if (isPassant(p, move)) {
        p->board[move->to] = CHESS_NONE;
        p->board[move->to + (p->black ? UP : -UP)] = undo->taken;
    }

    if (abs(p->board[move->from]) == CHESS_KING) {
        p->king[p->black] = move->from;
        if (abs(move->to - move->from) == 2) {
            uint8_t from;
            uint8_t to;
            castlingRook(move, &from, &to);
            p->board[from] = p->board[to];
            p->board[to] = CHESS_NONE;
        }
    }
}

/*
 * A list of moves being made.
 */
struct moveList {
    struct chessMove *moves;
    size_t count;
};

static void addMove(struct moveList *list, const uint8_t from, const uint8_t to,
                    const uint8_t promotion)
{
    const struct chessMove move = { from, to, promotion };
    list->moves[list->count++] = move;
}

static void addPawnMove(struct moveList *list, const uint8_t from,
                        const uint8_t to)
{
    if ((rankOf(to) != 0) && (rankOf(to) != 7)) {
        addMove(list, from, to, CHESS_NONE);
        return;
    }

    for (uint8_t kind = CHESS_QUEEN; kind >= CHESS_KNIGHT; kind--)
        addMove(list, from, to, kind);
}

static void pawnMoves(const struct chessPosition *p, const uint8_t from,
                      const bool captures, struct moveList *list)
{
    const int16_t ahead = p->black ? -UP : UP;
    const uint8_t start = p->black ? 6 : 1;
    const uint8_t last = p->black ? 1 : 6;

    for (int8_t aside = -1; aside <= 1; aside += 2) {
        const int16_t to = from + ahead + aside;
        if (!onBoard(to))
            continue;
        if ((to == p->passant)
            || ((p->board[to] != CHESS_NONE)
                && (isBlack(p->board[to]) != p->black)))
            addPawnMove(list, from, to);
    }

    if ((p->board[from + ahead] != CHESS_NONE)
        || (captures && (rankOf(from) != last)))
        return;
    addPawnMove(list, from, from + ahead);

    const int16_t jump = from + (2 * ahead);
    if ((rankOf(from) == start) && (p->board[jump] == CHESS_NONE))
        addMove(list, from, jump, CHESS_NONE);
}

static void pieceMoves(const struct chessPosition *p, const uint8_t from,
                       const bool captures, struct moveList *list)
{
    const uint8_t kind = abs(p->board[from]);
    const bool slides = (kind != CHESS_KNIGHT) && (kind != CHESS_KING);
    const int8_t *ways = (kind == CHESS_KNIGHT) ? knightSteps : kingSteps;
    const uint8_t first = (kind == CHESS_BISHOP) ? 4 : 0;
    const uint8_t end = (kind == CHESS_ROOK) ? 4 : 8;

    for (uint8_t i = first; i < end; i++) {
        for (int16_t to = from + ways[i]; onBoard(to); to += ways[i]) {
            const int8_t there = p->board[to];
            if ((there != CHESS_NONE) && (isBlack(there) == p->black))
                break;
            if ((there != CHESS_NONE) || !captures)
                addMove(list, from, to, CHESS_NONE);
            if ((there != CHESS_NONE) || !slides)
                break;
        }
    }
}

static void castlingMoves(const struct chessPosition *p, struct moveList *list)
{
    const uint8_t king = p->king[p->black];
    const uint8_t isShort = p->black ? CHESS_BLACK_SHORT : CHESS_WHITE_SHORT;
    const uint8_t isLong = p->black ? CHESS_BLACK_LONG : CHESS_WHITE_LONG;

    if (((p->castling & (isShort | isLong)) == 0) || inCheck(p, p->black))
        return;

    // The square the king lands on is checked as for every move
    if (((p->castling & isShort) != 0) && (p->board[king + 1] == CHESS_NONE)
        && (p->board[king + 2] == CHESS_NONE)
        && !attacked(p, king + 1, !p->black))
        addMove(list, king, king + 2, CHESS_NONE);
    if (((p->castling & isLong) != 0) && (p->board[king - 1] == CHESS_NONE)
        && (p->board[king - 2] == CHESS_NONE)
        && (p->board[king - 3] == CHESS_NONE)
        && !attacked(p, king - 1, !p->black))
        addMove(list, king, king - 2, CHESS_NONE);
}

/*
 * Moves that may leave the own king in check; only captures and promotions
 * if asked.
 */
static size_t roughMoves(const struct chessPosition *p, const bool captures,
                         struct chessMove *moves)
{
    struct moveList list = { moves, 0 };

    for (uint8_t from = 0; from < sizeof(p->board); from++) {
        if (!onBoard(from) || (p->board[from] == CHESS_NONE)
            || (isBlack(p->board[from]) != p->black))
            continue;
        if (abs(p->board[from]) == CHESS_PAWN)
            pawnMoves(p, from, captures, &list);
        else
            pieceMoves(p, from, captures, &list);
    }

    if (captures == false)
        castlingMoves(p, &list);
    return list.count;
}

size_t chess_moves(struct chessPosition *position, struct chessMove *moves)
{
    const size_t count = roughMoves(position, false, moves);
    size_t kept = 0;

    for (size_t i = 0; i < count; i++) {
        const struct undo undo = makeMove(position, &moves[i]);
        const bool legal = !inCheck(position, !position->black);
        unmakeMove(position, &moves[i], &undo);
        if (legal)
            moves[kept++] = moves[i];
    }

    return kept;
}

static uint32_t hashOf(const struct chessPosition *p)
{
    uint32_t hash = HASH_START;

    for (uint8_t square = 0; square < sizeof(p->board); square++) {
        if (onBoard(square))
            hash = (hash ^ (uint8_t)p->board[square]) * HASH_PRIME;
    }

    hash = (hash ^ p->castling) * HASH_PRIME;
    hash = (hash ^ p->passant) * HASH_PRIME;
    return (hash ^ p->black) * HASH_PRIME;
}

void chess_init(struct chessGame *game)
{
    static const uint8_t pieces[] = { CHESS_ROOK,   CHESS_KNIGHT, CHESS_BISHOP,
                                      CHESS_QUEEN,  CHESS_KING,   CHESS_BISHOP,
                                      CHESS_KNIGHT, CHESS_ROOK };
    struct chessPosition *p = &game->position;

    memset(game, 0, sizeof(*game));
    for (uint8_t file = 0; file < ARRAY_SIZE(pieces); file++) {
        p->board[CHESS_SQUARE(file, 0)] = pieces[file];
        p->board[CHESS_SQUARE(file, 1)] = CHESS_PAWN;
        p->board[CHESS_SQUARE(file, 6)] = -CHESS_PAWN;
        p->board[CHESS_SQUARE(file, 7)] = -(int8_t)pieces[file];
    }

    p->king[0] = CHESS_SQUARE(4, 0);
    p->king[1] = CHESS_SQUARE(4, 7);
    p->castling = CHESS_WHITE_SHORT | CHESS_WHITE_LONG | CHESS_BLACK_SHORT
                | CHESS_BLACK_LONG;
    p->passant = CHESS_OFF_BOARD;
    game->history[0] = hashOf(p);
    game->historyLength = 1;
}

/*
 * Whether the rules allow a move.
 */
static bool allowed(struct chessPosition *p, const struct chessMove *move)
{
    struct chessMove *moves = malloc(CHESS_MOVES_MAX * sizeof(*moves));
    bool found = false;

    if (moves == NULL)
        return false;

    const size_t count = chess_moves(p, moves);
    for (size_t i = 0; (i < count) && !found; i++)
        found = (moves[i].from == move->from) && (moves[i].to == move->to)
             && (moves[i].promotion == move->promotion);
    free(moves);
    return found;
}

bool chess_play(struct chessGame *game, const struct chessMove *move)
{
    if (!allowed(&game->position, move))
        return false;

    makeMove(&game->position, move);
    game->moves++;
    // Nothing before a capture or a pawn's move comes back
    if ((game->position.halfmoves == 0)
        || (game->historyLength >= CHESS_HISTORY))
        game->historyLength = 0;
    game->history[game->historyLength++] = hashOf(&game->position);
    return true;
}

/*
 * Neither side can mate: kings alone, or with one bishop or knight.
 */
static bool tooFewPieces(const struct chessPosition *p)
{
    uint8_t minor = 0;

    for (uint8_t square = 0; square < sizeof(p->board); square++) {
        const uint8_t kind = onBoard(square) ? abs(p->board[square]) :
                                               CHESS_NONE;
        if ((kind == CHESS_KNIGHT) || (kind == CHESS_BISHOP))
            minor++;
        else if ((kind != CHESS_NONE) && (kind != CHESS_KING))
            return false;
    }

    return minor <= 1;
}

static bool cameBack(const struct chessGame *game)
{
    const uint32_t now = game->history[game->historyLength - 1];
    uint8_t times = 0;

    for (uint8_t i = 0; i < game->historyLength; i++) {
        if (game->history[i] == now)
            times++;
    }

    return times >= DRAW_TIMES;
}

/*
 * Whether the side to move has any move.
 */
static bool canMove(struct chessPosition *p)
{
    struct chessMove *moves = malloc(CHESS_MOVES_MAX * sizeof(*moves));

    if (moves == NULL)
        return true;

    const size_t count = chess_moves(p, moves);
    free(moves);
    return count > 0;
}

uint8_t chess_status(struct chessGame *game)
{
    struct chessPosition *p = &game->position;
    const bool check = inCheck(p, p->black);

    if (!canMove(p))
        return check ? CHESS_MATE : CHESS_STALEMATE;
    if ((p->halfmoves >= DRAW_HALFMOVES) || tooFewPieces(p) || cameBack(game))
        return CHESS_DRAW;

    return check ? CHESS_CHECK : CHESS_PLAYING;
}

/*
 * Computer player
 */

static const int16_t values[] = { 0, 100, 310, 325, 500, 950, 0 };

/*
 * Worth of a piece where it stands: pawns far ahead, other pieces in the
 * middle, the king at the edge while there is a queen against it.
 */
static int16_t pieceWorth(const uint8_t square, const int8_t piece,
                          const bool endgame)
{
    const uint8_t kind = abs(piece);
    const uint8_t rank = isBlack(piece) ? (7 - rankOf(square)) : rankOf(square);
    const uint8_t file = square & 7;
    const uint8_t fromEdge = (file < 4) ? file : (7 - file);
    const uint8_t rankEdge = (rank < 4) ? rank : (7 - rank);
    const int16_t middle = (fromEdge + rankEdge) * CENTRE_POINTS;

    switch (kind) {
        case CHESS_PAWN:
            return values[kind] + (rank * PAWN_POINTS)
                 + ((fromEdge == 3) ? (rank * PAWN_POINTS) : 0);
        case CHESS_KNIGHT:
        case CHESS_BISHOP:
            return values[kind] + middle;
        case CHESS_KING:
            return endgame ? middle : -middle;
        default:
            return values[kind] + (middle / 4);
    }
}

/*
 * How good the position is for the side to move, by its pieces.
 */
static int16_t evaluate(const struct chessPosition *p)
{
    int16_t score = 0;
    bool queens = false;

    for (uint8_t square = 0; square < sizeof(p->board); square++) {
        if (onBoard(square) && (abs(p->board[square]) == CHESS_QUEEN))
            queens = true;
    }

    for (uint8_t square = 0; square < sizeof(p->board); square++) {
        if (!onBoard(square) || (p->board[square] == CHESS_NONE))
            continue;
        const int16_t worth = pieceWorth(square, p->board[square], !queens);
        score += isBlack(p->board[square]) ? -worth : worth;
    }

    return p->black ? -score : score;
}

/*
 * Order of moves: the best captures by the least pieces first.
 */
static int16_t promise(const struct chessPosition *p,
                       const struct chessMove *move)
{
    const uint8_t taken = abs(p->board[move->to]);
    int16_t score = values[move->promotion];

    if (taken != CHESS_NONE)
        score += (10 * values[taken]) - values[abs(p->board[move->from])];
    return score;
}

static void bestFirst(const struct chessPosition *p, struct chessMove *moves,
                      const size_t count)
{
    size_t best = 0;

    for (size_t i = 1; i < count; i++) {
        if (promise(p, &moves[i]) > promise(p, &moves[best]))
            best = i;
    }

    const struct chessMove move = moves[best];
    moves[best] = moves[0];
    moves[0] = move;
}

/*
 * Worth of the position for the side to move, between alpha and beta, by
 * negamax. Below depth 0 only captures are looked at.
 */
static int16_t look(struct search *s, const int8_t depth, const uint8_t ply,
                    int16_t alpha, const int16_t beta)
{
    struct chessPosition *p = &s->position;
    const bool captures = depth <= 0;

    if (captures) {
        const int16_t now = evaluate(p);
        if ((now >= beta) || (depth <= -QUIET_PLIES))
            return now;
        if (now > alpha)
            alpha = now;
    }
    if ((s->used + CHESS_MOVES_MAX) > SEARCH_MOVES)
        return evaluate(p);

    struct chessMove *moves = &s->moves[s->used];
    const size_t count = roughMoves(p, captures, moves);
    bool moved = false;
    s->used += count;

    for (size_t i = 0; (i < count) && (alpha < beta) && !*s->stop; i++) {
        bestFirst(p, &moves[i], count - i);
        const struct undo undo = makeMove(p, &moves[i]);
        if (!inCheck(p, !p->black)) {
            moved = true;
            const int16_t score = -look(s, depth - 1, ply + 1, -beta, -alpha);
            if (score > alpha)
                alpha = score;
        }
        unmakeMove(p, &moves[i], &undo);
    }

    s->used -= count;
    if (moved || captures || *s->stop)
        return alpha;

    // Mate, the sooner the worse, or stalemate
    return inCheck(p, p->black) ? (ply - SCORE_MATE) : 0;
}

/*
 * Mix the moves, so that the first of equal ones differs.
 */
static void shuffle(struct chessMove *moves, const size_t count,
                    uint32_t random)
{
    for (size_t i = count; i > 1; i--) {
        const size_t j = game_random(&random, i);
        const struct chessMove move = moves[i - 1];
        moves[i - 1] = moves[j];
        moves[j] = move;
    }
}

int chess_think(const struct chessPosition *position, const uint8_t depth,
                const uint32_t seed, const volatile bool *stop,
                struct chessMove *move)
{
    struct search *s = malloc(sizeof(*s));
    int16_t best = -SCORE_MAX;
    int ret = -ENOENT;

    if (s == NULL)
        return -ENOMEM;

    s->position = *position;
    s->stop = stop;
    s->used = chess_moves(&s->position, s->moves);
    shuffle(s->moves, s->used, seed);

    const size_t count = s->used;
    for (size_t i = 0; (i < count) && !*stop; i++) {
        bestFirst(&s->position, &s->moves[i], count - i);
        const struct undo undo = makeMove(&s->position, &s->moves[i]);
        const int16_t score = -look(s, depth - 1, 1, -SCORE_MAX, -best);
        unmakeMove(&s->position, &s->moves[i], &undo);
        if (!*stop && (score > best)) {
            best = score;
            *move = s->moves[i];
            ret = 0;
        }
    }

    free(s);
    return *stop ? -EINTR : ret;
}
