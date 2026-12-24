#include "rules.h"

/* Single source of truth for all 59 opcodes (plan.md §4).
 * Unique color + icon_id + <=6-word description per chip. */
static const OpDef k_ops[OP_COUNT] = {
    /* World / Motion (Ch.0-7) */
    { OP_MOVE,     "MOVE",     "STEP 1 TILE",             OPCAT_WORLD,   ARG_NONE,    0u, 0xE85D4Au,  0u, 0u, 0u },
    { OP_SPIKE,    "SPIKE",    "HAZARD CHECK",            OPCAT_WORLD,   ARG_NONE,    0u, 0xD63B4Bu,  1u, 0u, 0u },
    { OP_GOAL,     "GOAL",     "WIN CHECK",               OPCAT_WORLD,   ARG_NONE,    0u, 0x28A971u,  2u, 0u, 0u },
    { OP_DOOR,     "DOOR",     "PLATE GATE",              OPCAT_WORLD,   ARG_NONE,    1u, 0xC98A2Cu,  3u, 0u, 0u },
    { OP_BELT,     "BELT",     "CONVEYOR PUSH",           OPCAT_WORLD,   ARG_NONE,    1u, 0x3E7CB1u,  4u, 0u, 0u },
    { OP_SKIP,     "SKIP",     "OMIT NEXT",               OPCAT_CONTROL, ARG_NONE,    2u, 0x6C5B7Bu,  5u, 1u, 0u },
    { OP_CACHE,    "CACHE",    "LATCH NEXT DOOR",         OPCAT_WORLD,   ARG_NONE,    2u, 0xD97706u,  6u, 1u, 0u },
    { OP_TWICE,    "TWICE",    "RUN NEXT X2",             OPCAT_CONTROL, ARG_NONE,    1u, 0x2A9D8Fu,  7u, 1u, 0u },

    { OP_WAIT,     "WAIT",     "SETTLE PHASE",            OPCAT_WORLD,   ARG_NONE,    3u, 0x7C8798u,  8u, 0u, 0u },
    { OP_SWAP,     "SWAP",     "SWAP ADJACENT BOX",       OPCAT_WORLD,   ARG_NONE,    4u, 0xE07A5Fu,  9u, 0u, 0u },
    { OP_PUSH,     "PUSH",     "PUSH ALL ADJACENT",       OPCAT_WORLD,   ARG_NONE,    4u, 0xC9642Fu, 10u, 0u, 0u },
    { OP_PULL,     "PULL",     "PULL FRONT BOX",          OPCAT_WORLD,   ARG_NONE,    4u, 0x3B8296u, 11u, 0u, 0u },
    { OP_ROTATE,   "ROTATE",   "TURN FACING 90 DEG",      OPCAT_WORLD,   ARG_OPT_CCW, 4u, 0x5B8FD9u, 12u, 0u, 0u },
    { OP_TELEPORT, "PORTAL",   "WARP MATCHING PORTAL",    OPCAT_WORLD,   ARG_NONE,    4u, 0x8B5CF6u, 13u, 0u, 0u },
    { OP_PHASE,    "PHASE",    "TOGGLE GHOST WALK",       OPCAT_WORLD,   ARG_NONE,    4u, 0x6366F1u, 14u, 0u, 0u },
    { OP_LAUNCH,   "LAUNCH",   "SPRING JUMP 2 TILES",     OPCAT_WORLD,   ARG_NONE,    4u, 0xEC4899u, 15u, 0u, 0u },
    { OP_CLONE,    "CLONE",    "ECHO NEXT WORLD OP",      OPCAT_WORLD,   ARG_NONE,    5u, 0x14B8A6u, 16u, 1u, 0u },
    { OP_BURN,     "BURN",     "CUT FUSE OR LOCK",        OPCAT_WORLD,   ARG_NONE,    3u, 0xF97316u, 17u, 0u, 0u },
    { OP_TOGGLE,   "TOGGLE",   "FLIP TOGGLE TILES",       OPCAT_WORLD,   ARG_NONE,    3u, 0xA855F7u, 18u, 0u, 0u },
    { OP_FREEZE,   "FREEZE",   "SKIP NEXT BELT/SPIKE",    OPCAT_WORLD,   ARG_NONE,    4u, 0x38BDF8u, 19u, 0u, 0u },

    /* Control flow */
    { OP_NOP,      "NOP",      "SPACER NO-OP",            OPCAT_CONTROL, ARG_NONE,    2u, 0x94A3B8u, 20u, 0u, 0u },
    { OP_JMP,      "JMP",      "JUMP TO SLOT",            OPCAT_CONTROL, ARG_TARGET,  5u, 0xE11D48u, 21u, 0u, 1u },
    { OP_IF,       "IF",       "GUARD NEXT PATCH",        OPCAT_CONTROL, ARG_COND,    5u, 0xF59E0Bu, 22u, 0u, 0u },
    { OP_IFNOT,    "IFNOT",    "INVERTED GUARD",          OPCAT_CONTROL, ARG_COND,    5u, 0xD97706u, 23u, 0u, 0u },
    { OP_JZ,       "JZ",       "JUMP IF REG == 0",        OPCAT_CONTROL, ARG_REG_TGT, 5u, 0xBE123Cu, 24u, 0u, 1u },
    { OP_JNZ,      "JNZ",      "JUMP IF REG != 0",        OPCAT_CONTROL, ARG_REG_TGT, 5u, 0xFB7185u, 25u, 0u, 1u },
    { OP_LOOP,     "LOOP",     "REPEAT BLOCK N TIMES",    OPCAT_CONTROL, ARG_IMM,     6u, 0x0EA5E9u, 26u, 0u, 0u },
    { OP_ENDLOOP,  "ENDLOOP",  "CLOSE LOOP BLOCK",        OPCAT_CONTROL, ARG_NONE,    6u, 0x0284C7u, 27u, 0u, 0u },
    { OP_CALL,     "CALL",     "CALL SUBROUTINE",         OPCAT_CONTROL, ARG_TARGET,  7u, 0x7C3AEDu, 28u, 0u, 1u },
    { OP_RET,      "RET",      "RETURN FROM CALL",        OPCAT_CONTROL, ARG_NONE,    7u, 0x6D28D9u, 29u, 0u, 0u },
    { OP_HALT,     "HALT",     "STOP THIS TICK",          OPCAT_CONTROL, ARG_NONE,    5u, 0x475569u, 30u, 0u, 0u },
    { OP_LABEL,    "LABEL",    "WIRE ANCHOR SLOT",        OPCAT_CONTROL, ARG_IMM,     5u, 0x64748Bu, 31u, 0u, 0u },

    /* Data / ALU */
    { OP_SET,      "SET",      "SET REG TO VALUE",        OPCAT_ALU,     ARG_REG_IMM, 6u, 0x10B981u, 32u, 0u, 0u },
    { OP_INC,      "INC",      "ADD 1 TO REG",            OPCAT_ALU,     ARG_REG,     6u, 0x059669u, 33u, 0u, 0u },
    { OP_DEC,      "DEC",      "SUB 1 FROM REG",          OPCAT_ALU,     ARG_REG,     6u, 0x047857u, 34u, 0u, 0u },
    { OP_ADD,      "ADD",      "REG += SRC",              OPCAT_ALU,     ARG_REG_REG, 6u, 0x22C55Eu, 35u, 0u, 0u },
    { OP_SUB,      "SUB",      "REG -= SRC",              OPCAT_ALU,     ARG_REG_REG, 6u, 0x16A34Au, 36u, 0u, 0u },
    { OP_CMP,      "CMP",      "SET Z/N/C FROM A-B",      OPCAT_ALU,     ARG_REG_REG, 6u, 0x84CC16u, 37u, 0u, 0u },
    { OP_AND,      "AND",      "BITWISE AND",             OPCAT_ALU,     ARG_REG_REG, 8u, 0x4F46E5u, 38u, 0u, 0u },
    { OP_OR,       "OR",       "BITWISE OR",              OPCAT_ALU,     ARG_REG_REG, 8u, 0x4338CAu, 39u, 0u, 0u },
    { OP_XOR,      "XOR",      "BITWISE XOR",             OPCAT_ALU,     ARG_REG_REG, 8u, 0x3730A3u, 40u, 0u, 0u },
    { OP_NOT,      "NOT",      "BITWISE INVERT",          OPCAT_ALU,     ARG_REG,     8u, 0x6366F1u, 41u, 0u, 0u },
    { OP_SHL,      "SHL",      "SHIFT LEFT",              OPCAT_ALU,     ARG_REG_IMM, 8u, 0x2563EBu, 42u, 0u, 0u },
    { OP_SHR,      "SHR",      "SHIFT RIGHT",             OPCAT_ALU,     ARG_REG_IMM, 8u, 0x1D4ED8u, 43u, 0u, 0u },
    { OP_COPY,     "COPY",     "REG = SRC",               OPCAT_ALU,     ARG_REG_REG, 6u, 0x14B8A6u, 44u, 0u, 0u },
    { OP_RAND,     "RAND",     "SEEDED PRNG VALUE",       OPCAT_ALU,     ARG_REG,     8u, 0xC084FCu, 45u, 0u, 0u },
    { OP_MUL,      "MUL",      "REG *= SRC",              OPCAT_ALU,     ARG_REG_REG, 9u, 0xD946EFu, 46u, 0u, 0u },
    { OP_DIVMOD,   "DIVMOD",   "QUOT & R7 REM",           OPCAT_ALU,     ARG_REG_REG, 9u, 0xC026D3u, 47u, 0u, 0u },

    /* Memory / I/O */
    { OP_READ,     "READ",     "LOAD TAPE CELL",          OPCAT_MEM_IO,  ARG_REG,     6u, 0xF59E0Bu, 48u, 0u, 0u },
    { OP_WRITE,    "WRITE",    "STORE TAPE CELL",         OPCAT_MEM_IO,  ARG_REG,     6u, 0xEA580Cu, 49u, 0u, 0u },
    { OP_TL,       "TL",       "TAPE HEAD LEFT",          OPCAT_MEM_IO,  ARG_NONE,    6u, 0xB45309u, 50u, 0u, 0u },
    { OP_TR,       "TR",       "TAPE HEAD RIGHT",         OPCAT_MEM_IO,  ARG_NONE,    6u, 0xCA8A04u, 51u, 0u, 0u },
    { OP_PEEK,     "PEEK",     "READ MEMORY CELL",        OPCAT_MEM_IO,  ARG_REG_IMM, 7u, 0x0891B2u, 52u, 0u, 0u },
    { OP_POKE,     "POKE",     "WRITE MEMORY CELL",       OPCAT_MEM_IO,  ARG_REG_IMM, 7u, 0x0E7490u, 53u, 0u, 0u },
    { OP_PUSH_R,   "PUSH R",   "PUSH TO FABRIC STACK",    OPCAT_MEM_IO,  ARG_REG,     7u, 0x9333EAu, 54u, 0u, 0u },
    { OP_POP_R,    "POP R",    "POP FROM FABRIC STACK",   OPCAT_MEM_IO,  ARG_REG,     7u, 0x7E22CEu, 55u, 0u, 0u },
    { OP_SENSE,    "SENSE",    "READ BOARD FACT",         OPCAT_MEM_IO,  ARG_REG,     7u, 0x0D9488u, 56u, 0u, 0u },
    { OP_OUT,      "OUT",      "WRITE OUTPUT LAMP",       OPCAT_MEM_IO,  ARG_REG,     7u, 0x10B981u, 57u, 0u, 0u },
    { OP_IN,       "IN",       "READ INPUT SWITCH",       OPCAT_MEM_IO,  ARG_REG,     7u, 0x0284C7u, 58u, 0u, 0u },
};

static const char *const k_tag_names[TAG_COUNT] = {
    "NONE", "IF PLATE", "IF OPEN", "IF BOX", "IF ZERO", "ONCE", "AFTER", "WHILE",
};

static const char *const k_tag_descs[TAG_COUNT] = {
    "ALWAYS RUNS",
    "PLATE PRESSED",
    "DOOR IS OPEN",
    "BOX ADJACENT",
    "Z FLAG SET",
    "FIRST TICK ONLY",
    "IF PREV RAN",
    "REPEAT MAX 4X",
};

static const char *const k_cond_names[COND_COUNT] = {
    "Z", "NZ", "PLATE", "OPEN", "BOX", "WALL", "GOAL",
};

static const char *const k_cat_names[OPCAT_COUNT] = {
    "WORLD", "FLOW", "ALU", "MEM/IO",
};

const OpDef *rule_op_def(uint8_t op) {
    return op < OP_COUNT ? &k_ops[op] : &k_ops[OP_NOP];
}

const char *rule_op_name(uint8_t op) {
    return op < OP_COUNT ? k_ops[op].name : "?";
}

const char *rule_op_desc(uint8_t op) {
    return op < OP_COUNT ? k_ops[op].desc : "";
}

uint32_t rule_op_color(uint8_t op) {
    return op < OP_COUNT ? k_ops[op].color_hex : 0x525B6Cu;
}

bool rule_op_is_modifier(uint8_t op) {
    return op < OP_COUNT ? (k_ops[op].is_modifier != 0u) : false;
}

bool rule_op_is_jump(uint8_t op) {
    return op < OP_COUNT ? (k_ops[op].is_jump != 0u) : false;
}

bool rule_op_is_world(uint8_t op) {
    return op < OP_COUNT ? (k_ops[op].category == OPCAT_WORLD) : false;
}

const char *rule_tag_name(uint8_t tag) {
    return tag < TAG_COUNT ? k_tag_names[tag] : "NONE";
}

const char *rule_tag_desc(uint8_t tag) {
    return tag < TAG_COUNT ? k_tag_descs[tag] : "";
}

const char *rule_cond_name(uint8_t cond) {
    return cond < COND_COUNT ? k_cond_names[cond] : "Z";
}

const char *rule_cat_name(uint8_t cat) {
    return cat < OPCAT_COUNT ? k_cat_names[cat] : "?";
}

uint8_t rule_count_for_chapter(uint8_t chapter) {
    uint8_t c = 0u;
    for (uint8_t i = 0u; i < OP_COUNT; ++i) {
        if (k_ops[i].chapter <= chapter) c++;
    }
    return c;
}
