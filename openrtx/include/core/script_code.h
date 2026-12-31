/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SCRIPT_CODE_H
#define SCRIPT_CODE_H

#define SCRIPT_FORM_NAME_SIZE 24 ///< Of $form.NAME, with the NUL.

/**
 * Bytecode between core/script_compile.c and core/script_vm.c. Operands
 * follow the instruction, little endian, addresses 2 bytes. Never stored:
 * the numbers may change.
 */
enum scriptOp {
    SCRIPT_OP_END = 0, ///< End of the main program.
    SCRIPT_OP_STOP,    ///< End of the script.
    SCRIPT_OP_LINE,    ///< Line (2): a statement starts.
    SCRIPT_OP_NUMBER,  ///< Number (4): push it.
    SCRIPT_OP_TEXT,    ///< Length (1), bytes: push the text.
    SCRIPT_OP_VAR,     ///< Variable (1): push it.
    SCRIPT_OP_FIELD,   ///< enum scriptField (1): push it.
    SCRIPT_OP_SETTING, ///< Setting id (2): push it.
    SCRIPT_OP_STORE,   ///< Variable (1): pop into it.
    SCRIPT_OP_OR,      ///< Two operands from here to SCRIPT_OP_JOIN.
    SCRIPT_OP_AND,
    SCRIPT_OP_EQ,
    SCRIPT_OP_NE,
    SCRIPT_OP_LT,
    SCRIPT_OP_LE,
    SCRIPT_OP_GT,
    SCRIPT_OP_GE,
    SCRIPT_OP_CONTAINS,
    SCRIPT_OP_STARTS,
    SCRIPT_OP_ADD,
    SCRIPT_OP_SUB,
    SCRIPT_OP_MUL,
    SCRIPT_OP_DIV,
    SCRIPT_OP_MOD,
    SCRIPT_OP_JOIN, ///< Join two values as texts.
    SCRIPT_OP_NOT,
    SCRIPT_OP_NEG,
    SCRIPT_OP_JUMP,       ///< Address (2).
    SCRIPT_OP_JUMP_FALSE, ///< Address (2): pop, jump if it is false.
    SCRIPT_OP_LOOP_SET,   ///< Counter (1): pop into it.
    SCRIPT_OP_LOOP_NEXT,  ///< Counter (1), address (2): jump once done.
    SCRIPT_OP_CALL,       ///< Address (2).
    SCRIPT_OP_RETURN,
    SCRIPT_OP_HANDLER,    ///< Kind (1), argument (4), address after it (2).
    SCRIPT_OP_HANDLER_END,
    SCRIPT_OP_ARG,        ///< Pop, add an argument.
    SCRIPT_OP_RUN,        ///< Command (1), arguments (1), try (1).
    SCRIPT_OP_OUTPUT,     ///< enum scriptOutput (1): pop, write.
    SCRIPT_OP_SIGNAL,     ///< Pop length and pitch.
    SCRIPT_OP_DELAY,      ///< Pop ms.
    SCRIPT_OP_WAIT_BEGIN, ///< Timeout (1): with it, pop ms.
    SCRIPT_OP_WAIT,       ///< enum scriptEventType (1).
    SCRIPT_OP_FORM,       ///< Length (1), bytes: push the value of that name.
};

/**
 * What runs a handler block.
 */
enum scriptHandlerKind {
    SCRIPT_HANDLER_EVENT = 0, ///< Argument: enum scriptEventType.
    SCRIPT_HANDLER_EVERY,     ///< Argument: period, ms.
    SCRIPT_HANDLER_AT,        ///< Argument: minute of the day.
};

#endif // SCRIPT_CODE_H
