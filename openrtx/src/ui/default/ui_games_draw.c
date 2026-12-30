/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"

#ifdef CONFIG_GAMES

#include "core/graphics.h"
#include "core/theme.h"
#include "core/utils.h"
#include "ui/ui_games.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define FIELD_Y 15 ///< Top of the field, under the score.
#define SCORE_Y 11 ///< Base line of the score.
#define SCORE_FONT FONT_SIZE_6PT
#define LINE_HEIGHT 13
#define TEXT_MAX 24
#define BLOCK_CELL 6
#define SNAKE_CELL 8
#define TILE 28
#define MINE_CELL 13
#define MINE_X 2
#define SQUARE 14
#define STONE 15
#define STONE_X 27
#define GLYPH 10 ///< Side of a chess piece.

/// Chess pieces from the pawn to the king, a bit each pixel, own drawings.
static const uint16_t glyphs[][GLYPH] = {
    { 0x000, 0x030, 0x078, 0x078, 0x030, 0x030, 0x078, 0x078, 0x0FC, 0x1FE },
    { 0x040, 0x0F0, 0x1F8, 0x37C, 0x3FC, 0x19C, 0x03C, 0x078, 0x0FC, 0x1FE },
    { 0x030, 0x030, 0x058, 0x0DC, 0x0EC, 0x0FC, 0x078, 0x030, 0x0FC, 0x1FE },
    { 0x1B6, 0x1FE, 0x1FE, 0x0FC, 0x078, 0x078, 0x078, 0x0FC, 0x1FE, 0x1FE },
    { 0x030, 0x231, 0x333, 0x3B7, 0x1FE, 0x1FE, 0x0FC, 0x078, 0x0FC, 0x1FE },
    { 0x030, 0x078, 0x030, 0x1B6, 0x3FF, 0x3FF, 0x1FE, 0x0FC, 0x0FC, 0x1FE },
};

static const uint8_t pieceColors[BLOCKS_PIECES] = {
    PALETTE_CYAN, PALETTE_YELLOW, PALETTE_MAGENTA, PALETTE_GREEN,
    PALETTE_RED,  PALETTE_BLUE,   PALETTE_ORANGE,
};

static color_t palette(const uint8_t index)
{
    return theme_paletteColor(index);
}

static void box(const int16_t x, const int16_t y, const uint16_t width,
                const uint16_t height, const color_t color)
{
    const point_t start = { x, y };
    gfx_drawRect(start, width, height, color, true);
}

static void text(const int16_t x, const int16_t y, const textAlign_t align,
                 const color_t color, const char *fmt, ...)
{
    char buf[TEXT_MAX];
    const point_t pos = { x, y };
    va_list args;

    va_start(args, fmt);
    vsniprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    gfx_printBuffer(pos, SCORE_FONT, align, color, buf);
}

static void score(const textAlign_t align, const char *name,
                  const uint32_t value)
{
    text(2, SCORE_Y, align, theme_color(THEME_TEXT), "%s %lu", name,
         (unsigned long)value);
}

/*
 * A line beside the field.
 */
static void side(const int16_t x, const uint8_t line, const char *name)
{
    text(x, FIELD_Y + ((line + 1) * LINE_HEIGHT), TEXT_ALIGN_LEFT,
         theme_color(THEME_TEXT), "%s", name);
}

static void sideNumber(const int16_t x, const uint8_t line, const char *name,
                       const uint32_t value)
{
    side(x, line, name);
    text(x, FIELD_Y + ((line + 2) * LINE_HEIGHT), TEXT_ALIGN_LEFT,
         theme_color(THEME_ACCENT), "%lu", (unsigned long)value);
}

static void drawBreakout(const struct breakout *game)
{
    static const uint8_t colors[BREAKOUT_ROWS] = {
        PALETTE_RED,   PALETTE_ORANGE, PALETTE_YELLOW,
        PALETTE_GREEN, PALETTE_CYAN,
    };
    const int16_t left = (game->x / BREAKOUT_ONE) - BREAKOUT_BALL;
    const int16_t top = (game->y / BREAKOUT_ONE) - BREAKOUT_BALL;

    score(TEXT_ALIGN_LEFT, "Score", game->score);
    score(TEXT_ALIGN_RIGHT, "Balls", game->lives);

    for (uint8_t row = 0; row < BREAKOUT_ROWS; row++) {
        const int16_t y = FIELD_Y + BREAKOUT_BRICKS_TOP
                        + (row * BREAKOUT_BRICK_HEIGHT);
        for (uint8_t i = 0; i < BREAKOUT_COLUMNS; i++) {
            if ((game->bricks[row] & (1U << i)) != 0)
                box(i * BREAKOUT_BRICK_WIDTH, y, BREAKOUT_BRICK_WIDTH - 1,
                    BREAKOUT_BRICK_HEIGHT - 1, palette(colors[row]));
        }
    }

    box(game->paddle, FIELD_Y + BREAKOUT_PADDLE_Y, BREAKOUT_PADDLE_WIDTH, 3,
        theme_color(THEME_TEXT));
    if (top <= (BREAKOUT_HEIGHT - (2 * BREAKOUT_BALL)))
        box(left, FIELD_Y + top, 2 * BREAKOUT_BALL, 2 * BREAKOUT_BALL,
            theme_color(THEME_TEXT));
}

static void drawPong(const struct pong *game)
{
    const color_t color = theme_color(THEME_TEXT);
    const int16_t left = (game->x / PONG_ONE) - PONG_BALL;
    const int16_t top = (game->y / PONG_ONE) - PONG_BALL;

    score(TEXT_ALIGN_LEFT, "You", game->points[PONG_PLAYER]);
    score(TEXT_ALIGN_RIGHT, (game->remote == PONG_LOCAL) ? "Radio" : "They",
          game->points[PONG_COMPUTER]);

    for (int16_t y = FIELD_Y; y < (FIELD_Y + PONG_HEIGHT); y += 8)
        box(PONG_WIDTH / 2, y, 1, 4, theme_color(THEME_DIM));
    box(PONG_LEFT_X, FIELD_Y + (game->paddle[PONG_PLAYER] / PONG_ONE),
        PONG_PADDLE_WIDTH, PONG_PADDLE_HEIGHT, color);
    box(PONG_RIGHT_X, FIELD_Y + (game->paddle[PONG_COMPUTER] / PONG_ONE),
        PONG_PADDLE_WIDTH, PONG_PADDLE_HEIGHT, color);
    if ((left >= 0) && (left <= (PONG_WIDTH - (2 * PONG_BALL))) && (top >= 0)
        && (top <= (PONG_HEIGHT - (2 * PONG_BALL))))
        box(left, FIELD_Y + top, 2 * PONG_BALL, 2 * PONG_BALL,
            theme_color(THEME_ACCENT));
}

/*
 * Rows of the other player on their way, beside the field.
 */
static void drawComing(const int16_t x, const uint8_t rows)
{
    const int16_t height = rows * BLOCK_CELL;
    box(x, FIELD_Y + (BLOCKS_ROWS * BLOCK_CELL) - height, 3, height,
        palette(PALETTE_RED));
}

static void blockCell(const int16_t x, const int16_t y, const uint8_t kind)
{
    const uint8_t color = (kind < BLOCKS_PIECES) ? pieceColors[kind] :
                                                   PALETTE_LIGHT_GREY;
    box(x, y, BLOCK_CELL - 1, BLOCK_CELL - 1, palette(color));
}

static void drawPiece(const int16_t x, const int16_t y, const uint8_t kind,
                      const uint8_t rotation)
{
    for (uint8_t i = 0; i < (BLOCKS_BOX * BLOCKS_BOX); i++) {
        const uint8_t column = i % BLOCKS_BOX;
        const uint8_t row = i / BLOCKS_BOX;
        if (blocks_covers(kind, rotation, column, row))
            blockCell(x + (column * BLOCK_CELL), y + (row * BLOCK_CELL), kind);
    }
}

static void drawBlocks(const struct blocks *game)
{
    const int16_t left = 32;
    const int16_t right = left + (BLOCKS_COLUMNS * BLOCK_CELL);
    const int16_t bottom = FIELD_Y + (BLOCKS_ROWS * BLOCK_CELL);
    const color_t frame = theme_color(THEME_DIM);

    score(TEXT_ALIGN_LEFT, "Score", game->score);
    box(left - 2, FIELD_Y, 1, BLOCKS_ROWS * BLOCK_CELL, frame);
    box(right, FIELD_Y, 1, BLOCKS_ROWS * BLOCK_CELL, frame);
    box(left - 2, bottom, right - left + 3, 1, frame);

    for (uint8_t row = 0; row < BLOCKS_ROWS; row++) {
        for (uint8_t i = 0; i < BLOCKS_COLUMNS; i++) {
            if (game->cells[row][i] != 0)
                blockCell(left + (i * BLOCK_CELL), FIELD_Y + (row * BLOCK_CELL),
                          game->cells[row][i] - 1);
        }
    }
    if (game->over == false)
        drawPiece(left + (game->piece.x * BLOCK_CELL),
                  FIELD_Y + (game->piece.y * BLOCK_CELL), game->piece.kind,
                  game->piece.rotation);

    drawComing(left - 7, game->coming);
    side(right + 10, 0, "Next");
    drawPiece(right + 10, FIELD_Y + LINE_HEIGHT + 5, game->next, 0);
    sideNumber(right + 10, 3, "Lines", game->lines);
    sideNumber(right + 10, 5, "Level", game->level + 1);
}

static void snakeCell(const uint16_t cell, const color_t color)
{
    box((cell % SNAKE_COLUMNS) * SNAKE_CELL,
        FIELD_Y + ((cell / SNAKE_COLUMNS) * SNAKE_CELL), SNAKE_CELL - 1,
        SNAKE_CELL - 1, color);
}

static void snakeField(const uint16_t food)
{
    const point_t start = { 0, FIELD_Y - 1 };

    gfx_drawRect(start, SNAKE_COLUMNS * SNAKE_CELL,
                 (SNAKE_ROWS * SNAKE_CELL) + 1, theme_color(THEME_DIM), false);
    if (food < SNAKE_CELLS)
        snakeCell(food, palette(PALETTE_RED));
}

static void snakeBody(const struct snake *game, const uint8_t head,
                      const uint8_t body)
{
    for (uint16_t i = 0; i < game->length; i++)
        snakeCell(snake_cell(game, i),
                  palette((i == (game->length - 1)) ? head : body));
}

static void drawSnake(const struct snake *game)
{
    score(TEXT_ALIGN_LEFT, "Score", game->score);
    snakeField(game->food);
    snakeBody(game, PALETTE_YELLOW, PALETTE_GREEN);
}

static void drawDuel(const struct duel *game)
{
    const struct snake *own = &game->snakes[game->own];
    const struct snake *other = &game->snakes[1 - game->own];
    const bool steering = (game->phase == DUEL_STEERING);
    const uint8_t cells = steering ? game->cell : DUEL_ROUND;

    score(TEXT_ALIGN_LEFT, "You", own->score);
    text(2, SCORE_Y, TEXT_ALIGN_CENTER, theme_color(THEME_ACCENT), "%s",
         steering                      ? "Steer" :
         (game->phase == DUEL_WAITING) ? "Wait" :
                                         "Run");
    score(TEXT_ALIGN_RIGHT, "They", other->score);

    snakeField(game->food);
    if (game->phase != DUEL_RUNNING) {
        for (uint8_t i = 0; i < cells; i++) {
            if (game->trail[i] != DUEL_NOWHERE)
                snakeCell(game->trail[i], palette(PALETTE_DARK_GREEN));
        }
    }
    snakeBody(other, PALETTE_WHITE, PALETTE_MAGENTA);
    snakeBody(own, PALETTE_YELLOW, PALETTE_GREEN);
}

static void draw2048(const struct game2048 *game)
{
    static const uint8_t colors[] = {
        PALETTE_CHARCOAL, PALETTE_LIGHT_GREY, PALETTE_WHITE,   PALETTE_AMBER,
        PALETTE_ORANGE,   PALETTE_PINK,       PALETTE_RED,     PALETTE_YELLOW,
        PALETTE_LIME,     PALETTE_CYAN,       PALETTE_MAGENTA, PALETTE_WHITE,
    };

    score(TEXT_ALIGN_LEFT, "Score", game->score);
    for (uint8_t i = 0; i < (G2048_SIDE * G2048_SIDE); i++) {
        const uint8_t power = game->cells[i / G2048_SIDE][i % G2048_SIDE];
        const int16_t x = 24 + ((i % G2048_SIDE) * TILE);
        const int16_t y = FIELD_Y + ((i / G2048_SIDE) * TILE);
        const uint8_t color = (power < ARRAY_SIZE(colors)) ?
                                  power :
                                  (ARRAY_SIZE(colors) - 1);
        box(x, y, TILE - 1, TILE - 1, palette(colors[color]));
        if (power == 0)
            continue;

        char number[8];
        sniprintf(number, sizeof(number), "%lu", 1UL << power);
        const uint16_t width = gfx_getTextWidth(SCORE_FONT, number);
        text(x + ((TILE - width) / 2), y + 18, TEXT_ALIGN_LEFT,
             palette(PALETTE_BLACK), "%s", number);
    }
}

static void drawMine(const struct mines *game, const uint8_t cell,
                     const int16_t x, const int16_t y)
{
    static const uint8_t colors[] = {
        PALETTE_CYAN,   PALETTE_LIME, PALETTE_RED,    PALETTE_MAGENTA,
        PALETTE_ORANGE, PALETTE_PINK, PALETTE_YELLOW, PALETTE_WHITE,
    };
    const uint8_t around = cell & MINES_AROUND;
    const bool shown = (cell & MINES_OPEN) != 0;
    const bool mine = (cell & MINES_MINE) != 0;

    box(x, y, MINE_CELL - 1, MINE_CELL - 1,
        palette(shown ? PALETTE_CHARCOAL : PALETTE_LIGHT_GREY));
    if (mine && (shown || game->over))
        box(x + 3, y + 3, MINE_CELL - 7, MINE_CELL - 7,
            palette(shown ? PALETTE_RED : PALETTE_BLACK));
    else if ((cell & MINES_FLAG) != 0)
        box(x + 4, y + 2, 4, MINE_CELL - 5, palette(PALETTE_DARK_RED));
    else if (shown && (around > 0))
        text(x + 3, y + 10, TEXT_ALIGN_LEFT, palette(colors[around - 1]), "%u",
             around);
}

static void cursor(const int16_t x, const int16_t y, const uint16_t width,
                   const uint16_t height)
{
    const point_t start = { x, y };
    gfx_drawRect(start, width, height, palette(PALETTE_YELLOW), false);
}

static void drawMines(const struct gamePlay *play)
{
    const struct mines *game = &play->u.mines;

    score(TEXT_ALIGN_LEFT, "Mines", game->mines);
    score(TEXT_ALIGN_RIGHT, "Flags", game->flags);
    for (uint8_t row = 0; row < MINES_ROWS; row++) {
        for (uint8_t i = 0; i < MINES_COLUMNS; i++)
            drawMine(game, game->cells[row][i], MINE_X + (i * MINE_CELL),
                     FIELD_Y + 2 + (row * MINE_CELL));
    }
    cursor(MINE_X + (play->column * MINE_CELL) - 1,
           FIELD_Y + 1 + (play->row * MINE_CELL), MINE_CELL + 1, MINE_CELL + 1);
}

/*
 * A piece with an edge of the other colour.
 */
static void chessPiece(const int16_t x, const int16_t y, const int8_t piece)
{
    static const int8_t shifts[][2] = {
        { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { 0, 0 }
    };
    const uint16_t *glyph = glyphs[abs(piece) - 1];
    const color_t body = palette((piece > 0) ? PALETTE_WHITE : PALETTE_BLACK);
    const color_t edge = palette((piece > 0) ? PALETTE_BLACK :
                                               PALETTE_LIGHT_GREY);

    for (uint8_t i = 0; i < ARRAY_SIZE(shifts); i++) {
        const color_t color = (i == (ARRAY_SIZE(shifts) - 1)) ? body : edge;
        for (uint8_t row = 0; row < GLYPH; row++) {
            for (uint8_t column = 0; column < GLYPH; column++) {
                if ((glyph[row] & (0x200 >> column)) == 0)
                    continue;
                const point_t pos = { x + column + shifts[i][0],
                                      y + row + shifts[i][1] };
                gfx_setPixel(pos, color);
            }
        }
    }
}

static const char *chessTurn(const struct gamePlay *play)
{
    if (play->status == CHESS_MATE)
        return "Mate";
    if ((play->status == CHESS_STALEMATE) || (play->status == CHESS_DRAW))
        return "Draw";
    if (_ui_gameOwnTurn(play))
        return (play->status == CHESS_CHECK) ? "Check!" : "You";

    return (play->opponent == GAME_BY_RADIO) ? "Wait" : "Thinks";
}

static void drawChess(const struct gamePlay *play)
{
    const struct chessPosition *p = &play->u.chess.position;
    const int16_t panel = (8 * SQUARE) + 5;

    text(2, SCORE_Y, TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), "%s to move",
         p->black ? "Black" : "White");
    if (play->last.from != play->last.to)
        text(2, SCORE_Y, TEXT_ALIGN_RIGHT, theme_color(THEME_ACCENT),
             "%c%u-%c%u", 'a' + (play->last.from & 7),
             (play->last.from >> 4) + 1, 'a' + (play->last.to & 7),
             (play->last.to >> 4) + 1);

    for (uint8_t row = 0; row < 8; row++) {
        for (uint8_t i = 0; i < 8; i++) {
            // The own side is at the bottom
            const uint8_t square = play->second ? CHESS_SQUARE(7 - i, row) :
                                                  CHESS_SQUARE(i, 7 - row);
            const bool dark = ((i + row) & 1) != 0;
            const bool moved = (play->last.from != play->last.to)
                            && ((square == play->last.from)
                                || (square == play->last.to));
            const int16_t x = i * SQUARE;
            const int16_t y = FIELD_Y + (row * SQUARE);
            color_t color = dark ? (color_t){ 110, 80, 50, 255 } :
                                   (color_t){ 200, 170, 130, 255 };
            if (moved)
                color = palette(PALETTE_DARK_GREEN);
            if (square == play->from)
                color = palette(PALETTE_CYAN);

            box(x, y, SQUARE, SQUARE, color);
            if (p->board[square] != CHESS_NONE)
                chessPiece(x + 2, y + 2, p->board[square]);
        }
    }
    cursor(play->column * SQUARE, FIELD_Y + (play->row * SQUARE), SQUARE,
           SQUARE);

    side(panel, 0, chessTurn(play));
    sideNumber(panel, 2, "Move", (play->u.chess.moves / 2) + 1);
}

static void stone(const int16_t x, const int16_t y, const color_t color)
{
    box(x + 3, y + 1, STONE - 7, STONE - 3, color);
    box(x + 1, y + 3, STONE - 3, STONE - 7, color);
    box(x + 2, y + 2, STONE - 5, STONE - 5, color);
}

static void drawFour(const struct gamePlay *play)
{
    const struct four *game = &play->u.four;
    const int16_t top = FIELD_Y + STONE + 4;
    const int8_t side1 = four_side(game);

    if (four_over(game) == false)
        text(2, SCORE_Y, TEXT_ALIGN_LEFT, theme_color(THEME_TEXT), "%s: %s",
             (side1 > 0) ? "Yellow" : "Red",
             _ui_gameOwnTurn(play)             ? "your move" :
             (play->opponent == GAME_BY_RADIO) ? "wait" :
                                                 "thinks");

    box(STONE_X, top, FOUR_COLUMNS * STONE, FOUR_ROWS * STONE,
        palette(PALETTE_NAVY));
    for (uint8_t i = 0; i < FOUR_COLUMNS; i++) {
        for (uint8_t row = 0; row < FOUR_ROWS; row++) {
            const int8_t cell = game->cells[i][FOUR_ROWS - 1 - row];
            const uint8_t color = (cell == 0) ? PALETTE_BLACK :
                                  (cell > 0)  ? PALETTE_YELLOW :
                                                PALETTE_RED;
            stone(STONE_X + (i * STONE), top + (row * STONE), palette(color));
        }
    }
    if (four_over(game) == false)
        stone(STONE_X + (play->column * STONE), FIELD_Y + 1,
              palette((side1 > 0) ? PALETTE_YELLOW : PALETTE_RED));
}

void _ui_gameDraw(const struct gamePlay *play)
{
    switch (play->kind) {
        case GAME_BREAKOUT:
            drawBreakout(&play->u.breakout);
            break;
        case GAME_PONG:
            drawPong(&play->u.pong);
            break;
        case GAME_BLOCKS:
            drawBlocks(&play->u.blocks);
            break;
        case GAME_SNAKE:
            if (play->opponent == GAME_BY_RADIO)
                drawDuel(&play->u.duel);
            else
                drawSnake(&play->u.snake);
            break;
        case GAME_2048:
            draw2048(&play->u.g2048);
            break;
        case GAME_MINES:
            drawMines(play);
            break;
        case GAME_CHESS:
            drawChess(play);
            break;
        default:
            drawFour(play);
            break;
    }
}

#endif // CONFIG_GAMES
