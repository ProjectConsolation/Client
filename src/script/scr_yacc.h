#pragma once
#include "scr_stringlist.h"
#include <cstdio>
#include <Windows.h>

// The values are those of jb_mp_s.dll (they are the node types yyparse, 0x10222900, builds).
enum Enum_t : __int32
{
    ENUM_NOP = 0,
    ENUM_program = 1,
    ENUM_assignment = 2,
    ENUM_unknown_variable = 3,
    ENUM_local_variable = 4,
    ENUM_local_variable_frozen = 5,
    ENUM_primitive_expression = 6,
    ENUM_integer = 7,
    ENUM_float = 8,
    ENUM_minus_integer = 9,
    ENUM_minus_float = 10,
    ENUM_string = 11,
    ENUM_istring = 12,
    ENUM_array_variable = 13,
    ENUM_unknown_field = 14,
    ENUM_field_variable = 15,
    ENUM_field_variable_frozen = 16,
    ENUM_variable = 17,
    ENUM_function = 18,
    ENUM_call_expression = 19,
    ENUM_local_function = 20,
    ENUM_far_function = 21,
    ENUM_function_pointer = 22,
    ENUM_call = 23,
    ENUM_method = 24,
    ENUM_call_expression_statement = 25,
    ENUM_script_call = 26,
    ENUM_return = 27,
    ENUM_return2 = 28,
    ENUM_wait = 29,
    ENUM_script_thread_call = 30,
    ENUM_undefined = 31,
    ENUM_self = 32,
    ENUM_self_frozen = 33,
    ENUM_level = 34,
    ENUM_game = 35,
    ENUM_anim = 36,
    ENUM_if = 37,
    ENUM_if_else = 38,
    ENUM_while = 39,
    ENUM_for = 40,
    ENUM_inc = 41,
    ENUM_dec = 42,
    ENUM_binary_equals = 43,
    ENUM_statement_list = 44,
    ENUM_developer_statement_list = 45,
    ENUM_expression_list = 46,
    ENUM_bool_or = 47,
    ENUM_bool_and = 48,
    ENUM_binary = 49,
    ENUM_bool_not = 50,
    ENUM_bool_complement = 51,
    ENUM_size_field = 52,
    ENUM_self_field = 53,
    ENUM_precachetree = 54,
    ENUM_waittill = 55,
    ENUM_waittillmatch = 56,
    ENUM_waittillFrameEnd = 57,
    ENUM_notify = 58,
    ENUM_endon = 59,
    ENUM_switch = 60,
    ENUM_case = 61,
    ENUM_default = 62,
    ENUM_break = 63,
    ENUM_continue = 64,
    ENUM_expression = 65,
    ENUM_empty_array = 66,
    ENUM_animation = 67,
    ENUM_thread = 68,
    ENUM_begin_developer_thread = 69,
    ENUM_end_developer_thread = 70,
    ENUM_usingtree = 71,
    ENUM_false = 72,
    ENUM_true = 73,
    ENUM_animtree = 74,
    ENUM_breakon = 75,
    ENUM_breakpoint = 76,
    ENUM_prof_begin = 77,
    ENUM_prof_end = 78,
    ENUM_vector = 79,
    ENUM_object = 80,
    ENUM_thread_object = 81,
    ENUM_local = 82,
    ENUM_statement = 83,
    ENUM_bad_expression = 84,
    ENUM_bad_statement = 85,
    ENUM_include = 86,
    ENUM_argument = 87,
};

typedef struct
{
    FILE *yy_input_file;
    unsigned char *yy_ch_buf;
    unsigned char *yy_buf_pos;
    uint32_t yy_buf_size;
    int yy_n_chars;
    int yy_is_our_buffer;
    int yy_is_interactive;
    int yy_at_bol;
    int yy_fill_buffer;
    int yy_buffer_status;
} yy_buffer_state;

int __cdecl yyparse();
void __cdecl yy_load_buffer_state();
void __cdecl yy_flush_buffer(yy_buffer_state *b);

void __cdecl ScriptParse(union sval_u *parseData, unsigned char user);
