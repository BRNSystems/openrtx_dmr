/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "core/script.h"
#include "core/script_cmd.h"
#include "core/settings_table.h"

/*
 * A radio of the tests: it writes down what scripts do, one entry each.
 */
struct Radio {
    std::vector<std::string> done;
    int commandResult = 0;
    uint32_t outputWait = 0;
};

static int runCommand(void *ctx, uint8_t cmd, const char *args, size_t argc)
{
    Radio *radio = static_cast<Radio *>(ctx);
    std::string text = "cmd";

    REQUIRE(scriptCmd_countOk(cmd, argc));
    for (size_t i = 0; i < argc; i++) {
        text += std::string("|") + args;
        args += strlen(args) + 1;
    }
    radio->done.push_back(text);
    return radio->commandResult;
}

static void readField(void *, uint8_t field, struct scriptValue *value)
{
    if (field == SCRIPT_FIELD_MODE)
        script_setText(value, "fm");
    else
        script_setNumber(value, 100 + field);
}

static void readSetting(void *, uint16_t id, struct scriptValue *value)
{
    script_setNumber(value, id);
}

static uint32_t output(void *ctx, uint8_t out, const char *text)
{
    static const char *const prefixes[] = { "", "log:", "notify:" };
    Radio *radio = static_cast<Radio *>(ctx);

    radio->done.push_back(std::string(prefixes[out]) + text);
    return radio->outputWait;
}

static void signalUser(void *ctx, int32_t hz, int32_t ms)
{
    static_cast<Radio *>(ctx)->done.push_back("signal:" + std::to_string(hz)
                                              + ":" + std::to_string(ms));
}

static const struct script_ops ops = {
    runCommand, readField, readSetting, output, signalUser,
};

struct Text {
    const char *data;
    size_t left;
};

static int readText(void *ctx, void *buf, size_t len)
{
    Text *text = static_cast<Text *>(ctx);
    // Odd pieces, so that lines cross the reads
    size_t size = (text->left < len) ? text->left : len;
    size = (size > 7) ? 7 : size;

    memcpy(buf, text->data, size);
    text->data += size;
    text->left -= size;
    return size;
}

static int compile(const std::string &source, struct scriptProgram **program,
                   struct scriptError *error)
{
    Text text = { source.data(), source.size() };
    const struct scriptSource from = { &text, readText };

    error->text = nullptr;
    error->line = 0;
    return script_compile(&from, program, error);
}

/*
 * A script with its machine and clock.
 */
struct Runner {
    Radio radio;
    struct scriptMachine machine;
    struct scriptError error;
    struct scriptJob *job = nullptr;
    struct scriptClock clock = { 1000, 600 };
    int last = 1;

    explicit Runner(const std::string &source)
    {
        struct scriptProgram *program;
        memset(&machine, 0, sizeof(machine));
        const int ret = compile(source, &program, &error);
        INFO(source << " line " << error.line << ": "
                    << (error.text ? error.text : ""));
        REQUIRE(ret == 0);
        job = script_newJob(program);
        REQUIRE(job != nullptr);
    }

    ~Runner()
    {
        script_freeJob(job);
    }

    Runner(const Runner &) = delete;
    Runner &operator=(const Runner &) = delete;

    /*
     * Steps of 5 ms for a time, or until the script ends.
     */
    int run(uint32_t ms = 1000)
    {
        for (uint32_t t = 0; (t < ms) && (last > 0); t += 5) {
            last = script_step(job, &machine, &ops, &radio, &clock, &error);
            clock.now += 5;
            REQUIRE(machine.depth == 0);
        }
        return last;
    }

    void event(uint8_t type, const char *text = "", int32_t value = 0)
    {
        struct scriptEvent e = {};
        e.type = type;
        e.value = value;
        e.from = 1234;
        e.kind = "dmr";
        strncpy(e.text, text, sizeof(e.text) - 1);
        script_addEvent(&machine.events, &e);
    }
};

using Lines = std::vector<std::string>;

static Lines outputOf(const std::string &source)
{
    Runner r(source);
    r.run();
    INFO(source << ": " << (r.error.text ? r.error.text : "no error"));
    REQUIRE(r.last == 0);
    return r.radio.done;
}

static std::string valueOf(const std::string &expression)
{
    const Lines lines = outputOf("ECHO (" + expression + ")\n");
    REQUIRE(lines.size() == 1);
    return lines[0];
}

static void requireError(const std::string &source, uint16_t line,
                         const std::string &text = "")
{
    struct scriptProgram *program;
    struct scriptError error;
    INFO(source);
    REQUIRE(compile(source, &program, &error) < 0);
    REQUIRE(program == nullptr);
    REQUIRE(error.line == line);
    REQUIRE(error.text != nullptr);
    if (!text.empty())
        REQUIRE(text == error.text);
}

TEST_CASE("Script expressions", "[script]")
{
    REQUIRE(valueOf("1 + 2 * 3") == "7");
    REQUIRE(valueOf("(1 + 2) * 3") == "9");
    REQUIRE(valueOf("10 - 3 - 2") == "5");
    REQUIRE(valueOf("-3 + 5") == "2");
    REQUIRE(valueOf("- (2 + 3) * 2") == "-10");
    REQUIRE(valueOf("17 / 5 + 17 % 5") == "5");
    REQUIRE(valueOf("1 < 2 AND 2 <= 2") == "1");
    REQUIRE(valueOf("NOT 1 == 2") == "1");
    REQUIRE(valueOf("0 OR NOT 0") == "1");
    REQUIRE(valueOf("1 OR 0 AND 0") == "1");
    REQUIRE(valueOf("'a' + 1 + \"b\"") == "a1b");
    REQUIRE(valueOf("'Hello World' CONTAINS 'WORLD'") == "1");
    REQUIRE(valueOf("'Hello' STARTS 'he'") == "1");
    REQUIRE(valueOf("'Hello' STARTS 'lo'") == "0");
    REQUIRE(valueOf("'10' > 9") == "1");
    REQUIRE(valueOf("'abc' == 'abd'") == "0");
    REQUIRE(valueOf("2147483647") == "2147483647");
    REQUIRE(valueOf("$mode + '/' + $setting.volume_lock").substr(0, 3)
            == "fm/");
}

TEST_CASE("Script words", "[script]")
{
    REQUIRE(outputOf("SET a = 5\nECHO a$a b $$a '$a' \"x  $a\"\n")
            == Lines{ "a5 b $a $a x  5" });
    REQUIRE(outputOf("ECHO (1 + 1) two\n") == Lines{ "2 two" });
    REQUIRE(outputOf("  # nothing\n\n\tECHO x\r\n") == Lines{ "x" });
    REQUIRE(outputOf("ECHO no newline") == Lines{ "no newline" });
}

TEST_CASE("Script branches", "[script]")
{
    const std::string branches = "IF ($a == 1)\nECHO one\n"
                                 "ELIF ($a == 2)\nECHO two\n"
                                 "ELSE\nECHO more\nEND\nECHO end\n";

    REQUIRE(outputOf("SET a = 1\n" + branches) == Lines{ "one", "end" });
    REQUIRE(outputOf("SET a = 2\n" + branches) == Lines{ "two", "end" });
    REQUIRE(outputOf("SET a = 3\n" + branches) == Lines{ "more", "end" });
}

TEST_CASE("Script loops", "[script]")
{
    REQUIRE(outputOf("SET i = 0\nWHILE ($i < 3)\nSET i = $i + 1\n"
                     "IF ($i == 2)\nCONTINUE\nEND\nECHO $i\nEND\n")
            == Lines{ "1", "3" });
    REQUIRE(outputOf("LOOP 2\nLOOP 2\nECHO x\nEND\nEND\n")
            == Lines{ "x", "x", "x", "x" });
    REQUIRE(outputOf("SET i = 0\nLOOP\nSET i = $i + 1\nIF ($i > 4)\nBREAK\n"
                     "END\nEND\nECHO $i\n")
            == Lines{ "5" });
    REQUIRE(outputOf("LOOP 0\nECHO never\nEND\n").empty());
}

TEST_CASE("Script functions", "[script]")
{
    REQUIRE(outputOf("FUNCTION add a b\nIF ($a == 0)\nRETURN\nEND\n"
                     "SET sum = $a + $b\nEND\nCALL add 2 3\nECHO $sum\n"
                     "CALL add 0 9\nECHO $sum\n")
            == Lines{ "5", "5" });

    Runner deep("FUNCTION f\nCALL f\nEND\nCALL f\n");
    REQUIRE(deep.run() < 0);
    REQUIRE(std::string(deep.error.text) == "calls nested too deep");
}

TEST_CASE("Script steps are bounded in endless loops", "[script]")
{
    // Each returns: a loop without a statement boundary would hang here
    for (const char *source :
         { "LOOP\nEND\n", "WHILE (1)\nEND\n", "LOOP\nCONTINUE\nEND\n",
           "LOOP\nIF (0)\nEND\nEND\n" }) {
        Runner r(source);
        REQUIRE(r.run(500) == 1);
    }
}

TEST_CASE("Script errors name their line", "[script]")
{
    requireError("ECHO a\nFOO b\n", 2);
    requireError("nonsense 1\n", 1);
    requireError("IF (1)\nECHO a\n", 2);
    requireError("END\n", 1);
    requireError("ELSE\n", 1);
    requireError("BREAK\n", 1);
    requireError("RETURN\n", 1);
    requireError("SET rssi = 1\n", 1);
    requireError("SET a = $a\n", 1);
    requireError("SET a 1\n", 1);
    requireError("SET a = (1\n", 1);
    requireError("SET a = 1)\n", 1);
    requireError("SET a = 1 +\n", 1);
    requireError("SET a = 99999999999\n", 1);
    requireError("ECHO 'open\n", 1);
    requireError("ECHO $unknown\n", 1);
    requireError("ECHO $setting.pin\n", 1);
    requireError("ECHO $setting.nothing\n", 1);
    requireError("ECHO $event.nothing\n", 1);
    requireError("WAIT nothing\n", 1);
    requireError("freq\n", 1);
    requireError("CALL f\n", 1);
    requireError("EVERY 0.1\nEND\n", 1);
    requireError("AT 25:00\nEND\n", 1);
    requireError("IF (1)\nON key\nEND\nEND\n", 2);
    requireError("ECHO " + std::string(200, 'x') + "\n", 1);
}

TEST_CASE("Script limits are refused, not overrun", "[script]")
{
    std::string many;
    for (int i = 0; i <= SCRIPT_VARS_MAX; i++)
        many += "SET v" + std::to_string(i) + " = 1\n";
    requireError(many, SCRIPT_VARS_MAX + 1);

    many.clear();
    for (int i = 0; i <= SCRIPT_HANDLERS_MAX; i++)
        many += "ON key\nEND\n";
    requireError(many, 2 * SCRIPT_HANDLERS_MAX + 1);

    many.clear();
    for (int i = 0; i <= SCRIPT_LOOPS_MAX; i++)
        many += "LOOP 1\nEND\n";
    requireError(many, 2 * SCRIPT_LOOPS_MAX + 1);

    many.clear();
    for (int i = 0; i < 20; i++)
        many += "IF (1)\n";
    struct scriptProgram *program;
    struct scriptError error;
    REQUIRE(compile(many, &program, &error) == -EINVAL);

    many.clear();
    for (int i = 0; i < 200; i++)
        many += "ECHO aaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n";
    REQUIRE(compile(many, &program, &error) == -EFBIG);
    REQUIRE(program == nullptr);

    requireError("SET a = 1+(1+(1+(1+(1+(1+(1+(1+1)))))))\n", 1);
    requireError("SET a = ((((((((((((((1))))))))))))))\n", 1);
    requireError("SET a = " + std::string(13, '(') + std::string(13, ')')
                     + "\n",
                 1);
}

TEST_CASE("Script failures at run time", "[script]")
{
    const struct {
        const char *source;
        const char *text;
    } cases[] = {
        { "ECHO a\nECHO (1 / 0)\n", "division by zero" },
        { "ECHO a\nECHO (1 % 0)\n", "division by zero" },
        { "ECHO a\nECHO (2147483647 + 1)\n", "number too large" },
        { "ECHO a\nECHO ('x' * 2)\n", "not a number" },
        { "ECHO a\nDELAY ('x' + 'y')\n", "not a number" },
    };
    for (const auto &c : cases) {
        Runner r(c.source);
        INFO(c.source);
        REQUIRE(r.run() < 0);
        REQUIRE(r.error.line == 2);
        REQUIRE(std::string(r.error.text) == c.text);
    }

    // A text never outgrows its place
    Runner grow("SET a = 'x'\nLOOP 12\nSET a = $a + $a\nEND\nECHO $a\n");
    REQUIRE(grow.run() == 0);
    REQUIRE(grow.radio.done[0].size() == SCRIPT_TEXT_SIZE - 1);
}

TEST_CASE("Script commands", "[script]")
{
    SECTION("arguments")
    {
        REQUIRE(outputOf("SET f = 433500000\nfreq $f\nmode m17\n")
                == Lines{ "cmd|433500000", "cmd|m17" });
    }

    SECTION("a failure stops the script")
    {
        Runner r("ping\nECHO after\n");
        r.radio.commandResult = -EACCES;
        REQUIRE(r.run() == -EACCES);
        REQUIRE(r.error.line == 1);
        REQUIRE(std::string(r.error.text) == "access denied");
        REQUIRE(r.radio.done == Lines{ "cmd" });
    }

    SECTION("TRY and IF go on")
    {
        Runner r("TRY ping\nECHO $ok $error\nIF ping\nECHO yes\nELSE\n"
                 "ECHO no\nEND\n");
        r.radio.commandResult = -EBUSY;
        REQUIRE(r.run() == 0);
        REQUIRE(r.radio.done == Lines{ "cmd", "0 busy", "cmd", "no" });
    }
}

TEST_CASE("Script values from the air stay values", "[script]")
{
    Runner r("ON message\nsms $event.from $event.text\nECHO $event.text\n"
             "END\n");
    const char *evil = "x\nptt 10 $rssi '\" (1/0) raw 09";

    r.run(50);
    r.event(SCRIPT_EVT_MESSAGE, evil);
    REQUIRE(r.run(100) == 1);
    // One command, the text one argument of it
    REQUIRE(r.radio.done == Lines{ std::string("cmd|1234|") + evil, evil });
}

TEST_CASE("Script delays", "[script]")
{
    Runner r("DELAY 0.5\nECHO a\nDELAY (1 + 1)\nECHO b\n");
    r.run(450);
    REQUIRE(r.radio.done.empty());
    r.run(100);
    REQUIRE(r.radio.done.size() == 1);
    r.run(1800);
    REQUIRE(r.radio.done.size() == 1);
    r.run(300);
    REQUIRE(r.radio.done.size() == 2);
    REQUIRE(r.last == 0);
}

TEST_CASE("Script output can hold a script back", "[script]")
{
    Runner r("LOG a\nLOG b\n");
    r.radio.outputWait = 250;
    r.run(200);
    REQUIRE(r.radio.done == Lines{ "log:a" });
    r.run(100);
    REQUIRE(r.radio.done == Lines{ "log:a", "log:b" });
}

TEST_CASE("Script WAIT", "[script]")
{
    const std::string source = "WAIT message TIMEOUT 1 WHERE $event.text "
                               "STARTS 'go'\nECHO $ok $event.text\n";

    SECTION("the event")
    {
        Runner r(source);
        r.event(SCRIPT_EVT_MESSAGE, "go before");
        r.run(50);
        r.event(SCRIPT_EVT_KEY, "go");
        r.event(SCRIPT_EVT_MESSAGE, "stop");
        r.run(50);
        REQUIRE(r.radio.done.empty());
        r.event(SCRIPT_EVT_MESSAGE, "GO now");
        REQUIRE(r.run(50) == 0);
        REQUIRE(r.radio.done == Lines{ "1 GO now" });
    }

    SECTION("the timeout")
    {
        Runner r(source);
        r.run(950);
        REQUIRE(r.radio.done.empty());
        REQUIRE(r.run(100) == 0);
        REQUIRE(r.radio.done == Lines{ "0 " });
    }
}

TEST_CASE("Script ON", "[script]")
{
    SECTION("two blocks get each event, in order")
    {
        Runner r("ON key WHERE $event.value == 1\nECHO long $event.text\n"
                 "END\nON any\nECHO $event.name\nEND\nECHO main\n");
        r.run(50);
        r.event(SCRIPT_EVT_KEY, "f1", 1);
        r.event(SCRIPT_EVT_KEY, "f2", 0);
        r.event(SCRIPT_EVT_POWER_OFF);
        r.event(SCRIPT_EVT_STANDBY, "", 1);
        REQUIRE(r.run(200) == 1);
        r.event(SCRIPT_EVT_FILE, "/inbox/a.txt");
        r.event(SCRIPT_EVT_PICTURE);
        r.event(SCRIPT_EVT_DATA);
        REQUIRE(r.run(200) == 1);
        REQUIRE(r.radio.done
                == Lines{ "main", "long f1", "key", "key", "power_off",
                          "standby", "file", "picture", "data" });
    }

    SECTION("the main program goes on between blocks")
    {
        Runner r("ON key\nECHO key\nDELAY 0.1\nEND\nLOOP 3\nDELAY 0.2\n"
                 "ECHO tick\nEND\nSTOP\n");
        r.run(50);
        r.event(SCRIPT_EVT_KEY);
        REQUIRE(r.run(1000) == 0);
        REQUIRE(r.radio.done == Lines{ "key", "tick", "tick", "tick" });
    }

    SECTION("a flood drops the oldest")
    {
        Runner r("ON key\nECHO $event.value\nEND\n");
        r.run(50);
        for (int i = 0; i < 7; i++)
            r.event(SCRIPT_EVT_KEY, "", i);
        r.run(200);
        REQUIRE(r.radio.done == Lines{ "3", "4", "5", "6" });
    }
}

TEST_CASE("Script EVERY and AT", "[script]")
{
    SECTION("EVERY")
    {
        Runner r("EVERY 1\nECHO x\nEND\n");
        r.run(3500);
        REQUIRE(r.radio.done.size() == 3);
        // Late periods are not caught up
        r.clock.now += 60000;
        r.run(500);
        REQUIRE(r.radio.done.size() == 4);
    }

    SECTION("AT")
    {
        Runner r("AT 00:01\nECHO x\nEND\n");
        r.clock.minute = 23 * 60 + 59;
        r.run(50);
        r.clock.minute = 0;
        r.run(50);
        REQUIRE(r.radio.done.empty());
        r.clock.minute = 1;
        r.run(50);
        REQUIRE(r.radio.done.size() == 1);
        r.clock.minute = 2;
        r.run(50);
        REQUIRE(r.radio.done.size() == 1);
        // The clock set: past it, not run
        r.clock.minute = 23 * 60;
        r.run(50);
        r.clock.minute = 30;
        r.run(50);
        REQUIRE(r.radio.done.size() == 1);
    }

    SECTION("over the wrap of the tick")
    {
        Runner r("EVERY 1\nECHO x\nEND\n");
        r.clock.now = UINT32_MAX - 1500;
        r.run(3500);
        REQUIRE(r.radio.done.size() == 3);
    }
}

TEST_CASE("Script signals", "[script]")
{
    REQUIRE(outputOf("BEEP\nBEEP 440\nBEEP 440 50\nLED 1.5\nNOTIFY hi\n")
            == Lines{ "signal:1000:200", "signal:440:200", "signal:440:50",
                      "signal:0:1500", "notify:hi" });
}

TEST_CASE("Script compiler survives cut and changed text", "[script]")
{
    const std::string source =
        "FUNCTION f a b\nSET s = $a + (3 * -$b) % 7\nRETURN\nEND\n"
        "ON message WHERE $event.text CONTAINS 'x'\nLOG $event.from \"q $s\"\n"
        "END\nEVERY 5\nLED\nEND\nAT 12:30\nBEEP 1 2\nEND\nLOOP 3\n"
        "IF ping\nCALL f 1 2\nELIF NOT (1 OR 0)\nBREAK\nELSE\nTRY mode fm\n"
        "END\nEND\nWAIT key TIMEOUT 1 WHERE $event.value > 0\n";
    struct scriptProgram *program;
    struct scriptError error;

    for (size_t i = 0; i < source.size(); i++) {
        compile(source.substr(0, i), &program, &error);
        free(program);
        for (const char ch : { '\n', '(', ')', '$', '\'', ' ', '9', '.' }) {
            std::string changed = source;
            changed[i] = ch;
            if (compile(changed, &program, &error) < 0) {
                REQUIRE(program == nullptr);
                continue;
            }
            // What compiles also runs without harm
            Runner r(changed);
            r.event(SCRIPT_EVT_MESSAGE, "x");
            r.run(100);
            r.event(SCRIPT_EVT_MESSAGE, "x");
            r.run(100);
            free(program);
        }
    }
}
