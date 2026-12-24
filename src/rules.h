#ifndef PATCH_RULES_H
#define PATCH_RULES_H

/* Single source of truth for all opcodes, condition tags, categories,
 * descriptions, colors, and chapter unlocks (plan.md §4). */

#include <stdbool.h>
#include <stdint.h>

typedef enum OpCategory {
    OPCAT_WORLD   = 0,
    OPCAT_CONTROL = 1,
    OPCAT_ALU     = 2,
    OPCAT_MEM_IO  = 3,
    OPCAT_COUNT   = 4
} OpCategory;

typedef enum ArgSchema {
    ARG_NONE      = 0,
    ARG_OPT_CCW   = 1, /* ROTATE: a bit0 = CCW */
    ARG_TARGET    = 2, /* JMP, CALL: b = target slot */
    ARG_COND      = 3, /* IF, IFNOT: a = CondKind */
    ARG_REG_TGT   = 4, /* JZ, JNZ: a = reg, b = target slot */
    ARG_IMM       = 5, /* LOOP: b = count (1..15) */
    ARG_REG_IMM   = 6, /* SET, SHL, SHR, PEEK, POKE: a = reg, b = imm or reg */
    ARG_REG       = 7, /* INC, DEC, NOT, RAND, READ, WRITE, PUSH_R, POP_R, SENSE, OUT, IN */
    ARG_REG_REG   = 8  /* ADD, SUB, CMP, AND, OR, XOR, COPY, MUL, DIVMOD */
} ArgSchema;

typedef enum CondKind {
    COND_Z          = 0,
    COND_NZ         = 1,
    COND_PLATE      = 2,
    COND_OPEN       = 3,
    COND_BOX        = 4,
    COND_WALL_AHEAD = 5,
    COND_ON_TARGET  = 6,
    COND_COUNT      = 7
} CondKind;

/* All 59 opcodes from plan.md §4.1–§4.4. First 8 match legacy RuleKind 1:1. */
typedef enum OpKind {
    /* Legacy 8 (keep exact integer values for backwards compat) */
    OP_MOVE     = 0,
    OP_SPIKE    = 1,
    OP_GOAL     = 2,
    OP_DOOR     = 3,
    OP_BELT     = 4,
    OP_SKIP     = 5,
    OP_CACHE    = 6,
    OP_TWICE    = 7,

    /* Remaining World / Motion (§4.1) */
    OP_WAIT     = 8,
    OP_SWAP     = 9,
    OP_PUSH     = 10,
    OP_PULL     = 11,
    OP_ROTATE   = 12,
    OP_TELEPORT = 13,
    OP_PHASE    = 14,
    OP_LAUNCH   = 15,
    OP_CLONE    = 16,
    OP_BURN     = 17,
    OP_TOGGLE   = 18,
    OP_FREEZE   = 19,

    /* Control flow (§4.2) */
    OP_NOP      = 20,
    OP_JMP      = 21,
    OP_IF       = 22,
    OP_IFNOT    = 23,
    OP_JZ       = 24,
    OP_JNZ      = 25,
    OP_LOOP     = 26,
    OP_ENDLOOP  = 27,
    OP_CALL     = 28,
    OP_RET      = 29,
    OP_HALT     = 30,
    OP_LABEL    = 31,

    /* Data / ALU (§4.3) */
    OP_SET      = 32,
    OP_INC      = 33,
    OP_DEC      = 34,
    OP_ADD      = 35,
    OP_SUB      = 36,
    OP_CMP      = 37,
    OP_AND      = 38,
    OP_OR       = 39,
    OP_XOR      = 40,
    OP_NOT      = 41,
    OP_SHL      = 42,
    OP_SHR      = 43,
    OP_COPY     = 44,
    OP_RAND     = 45,
    OP_MUL      = 46,
    OP_DIVMOD   = 47,

    /* Memory / I/O (§4.4) */
    OP_READ     = 48,
    OP_WRITE    = 49,
    OP_TL       = 50,
    OP_TR       = 51,
    OP_PEEK     = 52,
    OP_POKE     = 53,
    OP_PUSH_R   = 54,
    OP_POP_R    = 55,
    OP_SENSE    = 56,
    OP_OUT      = 57,
    OP_IN       = 58,

    OP_COUNT    = 59
} OpKind;

/* Condition tags (§4.5). Combine with PFLAG_NOT or PFLAG_SEALED in Patch.flags. */
typedef enum PatchTag {
    TAG_NONE     = 0,
    TAG_IF_PLATE = 1,
    TAG_IF_OPEN  = 2,
    TAG_IF_BOX   = 3,
    TAG_IF_ZERO  = 4,
    TAG_ONCE     = 5,
    TAG_AFTER    = 6,
    TAG_WHILE    = 7,
    TAG_COUNT    = 8
} PatchTag;

/* Patch.flags bits */
#define PFLAG_NOT        0x01u /* invert condition tag */
#define PFLAG_SEALED     0x02u /* cannot be edited/deleted/reordered */
#define PFLAG_B_IS_REG   0x04u /* arg b names a register instead of immediate */
#define PFLAG_CCW        0x08u /* ROTATE counter-clockwise */
#define PFLAG_ONCE_FIRED 0x10u /* runtime latch for TAG_ONCE */

typedef struct OpDef {
    uint8_t     id;
    const char *name;
    const char *desc;       /* <= 6 words */
    uint8_t     category;   /* OpCategory */
    uint8_t     arg_schema; /* ArgSchema */
    uint8_t     chapter;    /* chapter unlocked (0..9) */
    uint32_t    color_hex;  /* distinct accent color */
    uint8_t     icon_id;    /* unique shape silhouette */
    uint8_t     is_modifier;/* SKIP / CACHE / TWICE / CLONE */
    uint8_t     is_jump;    /* JMP / JZ / JNZ / CALL */
} OpDef;

const OpDef *rule_op_def(uint8_t op);
const char  *rule_op_name(uint8_t op);
const char  *rule_op_desc(uint8_t op);
uint32_t     rule_op_color(uint8_t op);
bool         rule_op_is_modifier(uint8_t op);
bool         rule_op_is_jump(uint8_t op);
bool         rule_op_is_world(uint8_t op);
const char  *rule_tag_name(uint8_t tag);
const char  *rule_tag_desc(uint8_t tag);
const char  *rule_cond_name(uint8_t cond);
const char  *rule_cat_name(uint8_t cat);
uint8_t      rule_count_for_chapter(uint8_t chapter);

#endif
