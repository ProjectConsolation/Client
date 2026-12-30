#include <universal/q_shared.h>
#include "../qcommon/qcommon.h"
#include "scr_yacc.h"
#include "scr_parsetree.h"
#include <cstdint>
#include <cstring>
#include "scr_main.h"
#include "scr_compiler.h"

#include "scr_yacc_structs.h"
#include "scr_vm.h"
#include "scr_parser.h"

static int __cdecl yylex();

struct stype_t
{
	sval_u val;
	uint32_t pos;
};

#define YY_BUF_SIZE 0x4000
#define YY_END_OF_BUFFER 95
#define YY_STATE_EOF_BASE 96

#define YYINITDEPTH 200
#define YYMAXDEPTH 10000

uint32_t g_out_pos;
uint32_t g_sourcePos;
unsigned char g_parse_user;
sval_u g_dummyVal;
static int yy_init = 1;
static yy_buffer_state *yy_current_buffer;
static int yy_start;
static int yy_n_chars;
static unsigned char *yy_c_buf_p;
unsigned char *yytext;
FILE *yyin = 0;
FILE *yyout = 0;
static char yy_hold_char;
unsigned char ch_buf[YY_BUF_SIZE];
sval_u yaccResult;
int yynerrs;
static int yy_last_accepting_state;
static unsigned char *yy_last_accepting_cpos;
static int yy_did_buffer_switch_on_eof;
stype_t yylval;
int yyleng;
int yychar;

static void __cdecl IntegerValue(char *str)
{
	sscanf(str, "%d", &yylval.val.intValue);
}

static void __cdecl FloatValue(char *str)
{
	sscanf(str, "%f", &yylval.val.floatValue);
}

// jb_mp_s: 0x102215F0
static int StringValue(unsigned char *str, int len)
{
	char string[8192];
	char *out;

	if (len >= 0x2000)
	{
		CompileError(g_sourcePos, "max string length exceeded: \"%s\"", str);
		return 0;
	}

	for (out = string; len; ++str)
	{
		--len;
		if (*str != '\\')
		{
			*out = *str;
		}
		else
		{
			if (!len)
				break;
			const char c = *++str;
			switch (c)
			{
			case 'n':
				*out = '\n';
				break;
			case 'r':
				*out = '\r';
				break;
			case 't':
				*out = '\t';
				break;
			default:
				*out = c;
				break;
			}
			--len;
		}
		++out;
	}
	*out = 0;
	yylval.val.stringValue = SL_GetString_(string, g_parse_user, MT_TYPE_SCRIPT_PARSE);
	return 1;
}

// jb_mp_s: 0x102215A0
static uint32_t LowerCase(uint32_t strVal)
{
	return SL_ConvertToLowercase(strVal, g_parse_user, MT_TYPE_SCRIPT_PARSE);
}

// jb_mp_s: 0x10221090
void yy_load_buffer_state()
{
	yy_n_chars = yy_current_buffer->yy_n_chars;
	yy_c_buf_p = yy_current_buffer->yy_buf_pos;
	yytext = yy_c_buf_p;
	yyin = yy_current_buffer->yy_input_file;
	yy_hold_char = *yy_c_buf_p;
}

// jb_mp_s: 0x102212D0
void yy_flush_buffer(yy_buffer_state *b)
{
	if (!b)
		return;

	b->yy_n_chars = 0;
	b->yy_ch_buf[0] = 0;
	b->yy_ch_buf[1] = 0;
	b->yy_buf_pos = &b->yy_ch_buf[0];
	b->yy_at_bol = 1;
	b->yy_buffer_status = 0;

	if (b == yy_current_buffer)
		yy_load_buffer_state();
}

// jb_mp_s: 0x102210C0
static __forceinline int yy_try_NUL_trans(int yy_current_state)
{
	unsigned char yy_c = 1;
	if (yy_accept[yy_current_state])
	{
		yy_last_accepting_state = yy_current_state;
		yy_last_accepting_cpos = yy_c_buf_p;
	}
	while (yy_chk[yy_base[yy_current_state] + yy_c] != yy_current_state)
	{
		yy_current_state = (int)yy_def[yy_current_state];
		if (yy_current_state >= YY_FIRST_TEMPLATE)
			yy_c = (unsigned char)yy_meta[(unsigned int)yy_c];
	}
	yy_current_state = yy_nxt[yy_base[yy_current_state] + (unsigned int)yy_c];
	const int yy_is_jam = yy_current_state == YY_JAM_STATE;
	return yy_is_jam ? 0 : yy_current_state;
}

// jb_mp_s: 0x10221160
static int yy_get_previous_state()
{
	int yy_current_state = yy_start;

	for (unsigned char *yy_cp = yytext; yy_cp < yy_c_buf_p; ++yy_cp)
	{
		unsigned char yy_c = *yy_cp ? (unsigned char)yy_ec[*yy_cp] : 1;

		if (yy_accept[yy_current_state])
		{
			yy_last_accepting_state = yy_current_state;
			yy_last_accepting_cpos = yy_cp;
		}
		while (yy_chk[yy_base[yy_current_state] + yy_c] != yy_current_state)
		{
			yy_current_state = (int)yy_def[yy_current_state];
			if (yy_current_state >= YY_FIRST_TEMPLATE)
				yy_c = (unsigned char)yy_meta[(unsigned int)yy_c];
		}
		yy_current_state = yy_nxt[yy_base[yy_current_state] + (unsigned int)yy_c];
	}
	return yy_current_state;
}

static LPVOID __cdecl yy_flex_alloc(uint32_t size)
{
	return malloc(size);
}

static void yy_fatal_error(const char *msg)
{
	fprintf(stderr, "%s\n", msg);
	exit(2);
}

static void *yy_flex_realloc(void *ptr, uint32_t size)
{
	return realloc(ptr, size);
}

void __cdecl yy_init_buffer(yy_buffer_state *b, FILE *file)
{
	yy_flush_buffer(b);
	b->yy_input_file = file;
	b->yy_fill_buffer = 1;
	b->yy_is_interactive = 0;
}

// jb_mp_s: 0x10221350
yy_buffer_state *yy_create_buffer(FILE *file, int size)
{
	yy_buffer_state *b;

	b = (yy_buffer_state *)yy_flex_alloc(sizeof(yy_buffer_state));
	if (!b)
	{
		yy_fatal_error("out of dynamic memory in yy_create_buffer()");
	}

	b->yy_buf_size = size;
	b->yy_ch_buf = (unsigned char*)yy_flex_alloc(b->yy_buf_size + 2);
	if (!b->yy_ch_buf)
	{
		yy_fatal_error("out of dynamic memory in yy_create_buffer()");
	}

	b->yy_is_our_buffer = 1;
	yy_init_buffer(b, file);
	return b;
}

static void __cdecl TextValue(char *str, int len)
{
	yylval.val.stringValue = SL_GetStringOfSize(str, 0, len + 1, MT_TYPE_SCRIPT_PARSE);
}

// jb_mp_s: 0x102213C0
__declspec(noinline) void yyrestart(FILE *input_file)
{
	if (!yy_current_buffer)
	{
		yy_current_buffer = yy_create_buffer(yyin, YY_BUF_SIZE);
	}

	yy_init_buffer(yy_current_buffer, input_file);
	yy_load_buffer_state();
}

// jb_mp_s: 0x10221420
static int yy_get_next_buffer()
{
	unsigned char *dest = yy_current_buffer->yy_ch_buf;
	unsigned char *source = yytext;
	int number_to_move;
	int ret_val;

	if (yy_c_buf_p > &dest[yy_n_chars + 1])
	{
		yy_fatal_error("fatal flex scanner internal error--end of buffer missed");
	}

	if (!yy_current_buffer->yy_fill_buffer)
	{
		return yy_c_buf_p - yytext == 1 ? 1 : 2;
	}

	number_to_move = (int)(yy_c_buf_p - yytext - 1);
	for (int i = 0; i < number_to_move; ++i)
	{
		*dest++ = *source++;
	}

	if (yy_current_buffer->yy_buffer_status == 2)
	{
		yy_n_chars = 0;
		yy_current_buffer->yy_n_chars = 0;
	}
	else
	{
		int num_to_read = yy_current_buffer->yy_buf_size - number_to_move - 1;
		while (num_to_read <= 0)
		{
			yy_buffer_state *b = yy_current_buffer;
			const int yy_c_buf_p_offset = (int)(yy_c_buf_p - b->yy_ch_buf);

			if (b->yy_is_our_buffer)
			{
				const int new_size = b->yy_buf_size * 2;
				if (new_size <= 0)
					b->yy_buf_size += b->yy_buf_size / 8;
				else
					b->yy_buf_size *= 2;

				b->yy_ch_buf = (unsigned char *)yy_flex_realloc(b->yy_ch_buf, b->yy_buf_size + 2);
			}
			else
			{
				b->yy_ch_buf = 0;
			}

			if (!b->yy_ch_buf)
			{
				yy_fatal_error("fatal error - scanner input buffer overflow");
			}

			yy_c_buf_p = &b->yy_ch_buf[yy_c_buf_p_offset];
			num_to_read = yy_current_buffer->yy_buf_size - number_to_move - 1;
		}

		if (num_to_read > 0x2000)
		{
			num_to_read = 0x2000;
		}

		yy_n_chars = Scr_ScanFile(&yy_current_buffer->yy_ch_buf[number_to_move], num_to_read);
		yy_current_buffer->yy_n_chars = yy_n_chars;
	}

	if (yy_n_chars == 0)
	{
		if (number_to_move == 0)
		{
			ret_val = 1;
			yyrestart(yyin);
		}
		else
		{
			ret_val = 2;
			yy_current_buffer->yy_buffer_status = 2;
		}
	}
	else
	{
		ret_val = 0;
	}

	yy_n_chars += number_to_move;
	yy_current_buffer->yy_ch_buf[yy_n_chars] = 0;
	yy_current_buffer->yy_ch_buf[yy_n_chars + 1] = 0;
	yytext = yy_current_buffer->yy_ch_buf;
	return ret_val;
}

static void yy_user_action()
{
	yylval.pos = g_out_pos;
	g_sourcePos = g_out_pos;
	g_out_pos += yyleng;
}

// jb_mp_s: 0x102216F0
static int __cdecl yylex()
{
	int yy_current_state;
	int yy_act;
	unsigned char *yy_cp;
	unsigned char *yy_bp;

	if (yy_init)
	{
		yy_init = 0;
		if (!yy_start)
			yy_start = 1;

		if (!yyin)
			yyin = stdin;

		if (!yyout)
			yyout = stdout;

		if (!yy_current_buffer)
			yy_current_buffer = yy_create_buffer(yyin, YY_BUF_SIZE);

		yy_load_buffer_state();
	}

	while (1)
	{
		yy_cp = yy_c_buf_p;
		*yy_cp = yy_hold_char;
		yy_bp = yy_cp;
		yy_current_state = yy_start;

	yy_match:
		do
		{
			unsigned char yy_c = (unsigned char)yy_ec[*yy_cp];
			if (yy_accept[yy_current_state])
			{
				yy_last_accepting_state = yy_current_state;
				yy_last_accepting_cpos = yy_cp;
			}
			while (yy_chk[yy_base[yy_current_state] + yy_c] != yy_current_state)
			{
				yy_current_state = (int)yy_def[yy_current_state];
				if (yy_current_state >= YY_FIRST_TEMPLATE)
					yy_c = (unsigned char)yy_meta[(unsigned int)yy_c];
			}
			yy_current_state = yy_nxt[yy_base[yy_current_state] + (unsigned int)yy_c];
			++yy_cp;
		} while (yy_base[yy_current_state] != YY_JAM_BASE);

	yy_find_action:
		yy_act = yy_accept[yy_current_state];
		if (!yy_act)
		{
			yy_cp = yy_last_accepting_cpos;
			yy_act = yy_accept[yy_last_accepting_state];
		}

		yytext = yy_bp;
		yyleng = (int)(yy_cp - yy_bp);
		yy_hold_char = *yy_cp;
		*yy_cp = 0;
		yy_c_buf_p = yy_cp;

	do_action:
		switch (yy_act)
		{
		case 0:
			*yy_cp = yy_hold_char;
			yy_cp = yy_last_accepting_cpos;
			yy_current_state = yy_last_accepting_state;
			goto yy_find_action;

		case 1:
		case 3:
		case 4:
		case 5:
			yy_user_action();
			continue;

		case 2:
			yy_user_action();
			yy_start = 3;
			continue;

		case 6:
			yy_user_action();
			yy_start = 5;
			continue;

		case 7:
			yy_user_action();
			return StringValue(yytext + 1, yyleng - 2) ? 259 : 257;

		case 8:
			yy_user_action();
			return StringValue(yytext + 2, yyleng - 3) ? 260 : 257;

		case 9:
			yy_user_action();
			return 261;

		case 10:
			yy_user_action();
			return 262;

		case 11:
			yy_user_action();
			return 263;

		case 12:
			yy_user_action();
			return 264;

		case 13:
			yy_user_action();
			return 265;

		case 14:
			yy_user_action();
			return 266;

		case 15:
			yy_user_action();
			return 267;

		case 16:
			yy_user_action();
			return 268;

		case 17:
			yy_user_action();
			return 269;

		case 18:
			yy_user_action();
			return 270;

		case 19:
			yy_user_action();
			return 271;

		case 20:
			yy_user_action();
			return 272;

		case 21:
			yy_user_action();
			return 273;

		case 22:
			yy_user_action();
			return 274;

		case 23:
			yy_user_action();
			return 275;

		case 24:
			yy_user_action();
			return 276;

		case 25:
			yy_user_action();
			return 277;

		case 26:
			yy_user_action();
			return 278;

		case 27:
			yy_user_action();
			return 279;

		case 28:
			yy_user_action();
			return 280;

		case 29:
			yy_user_action();
			return 281;

		case 30:
			yy_user_action();
			return 282;

		case 31:
			yy_user_action();
			return 283;

		case 32:
			yy_user_action();
			return 284;

		case 33:
			yy_user_action();
			return 285;

		case 34:
			yy_user_action();
			return 286;

		case 35:
			yy_user_action();
			IntegerValue((char *)yytext);
			return 287;

		case 36:
			yy_user_action();
			FloatValue((char *)yytext);
			return 288;

		case 37:
			yy_user_action();
			return 290;

		case 38:
			yy_user_action();
			return 289;

		case 39:
			yy_user_action();
			return 294;

		case 40:
			yy_user_action();
			return 291;

		case 41:
			yy_user_action();
			return 293;

		case 42:
			yy_user_action();
			return 292;

		case 43:
			yy_user_action();
			return 295;

		case 44:
			yy_user_action();
			return 296;

		case 45:
			yy_user_action();
			return 297;

		case 46:
			yy_user_action();
			return 298;

		case 47:
			yy_user_action();
			return 299;

		case 48:
			yy_user_action();
			return 300;

		case 49:
			yy_user_action();
			return 301;

		case 50:
			yy_user_action();
			return 302;

		case 51:
			yy_user_action();
			return 303;

		case 52:
			yy_user_action();
			return 304;

		case 53:
			yy_user_action();
			return 305;

		case 54:
			yy_user_action();
			return 306;

		case 55:
			yy_user_action();
			return 307;

		case 56:
			yy_user_action();
			return 308;

		case 57:
			yy_user_action();
			return 309;

		case 58:
			yy_user_action();
			return 310;

		case 59:
			yy_user_action();
			return 311;

		case 60:
			yy_user_action();
			return 312;

		case 61:
			yy_user_action();
			return 313;

		case 62:
			yy_user_action();
			return 314;

		case 63:
			yy_user_action();
			return 315;

		case 64:
			yy_user_action();
			return 316;

		case 65:
			yy_user_action();
			return 317;

		case 66:
			yy_user_action();
			return 318;

		case 67:
			yy_user_action();
			return 319;

		case 68:
			yy_user_action();
			return 320;

		case 69:
			yy_user_action();
			return 321;

		case 70:
			yy_user_action();
			return 322;

		case 71:
			yy_user_action();
			return 323;

		case 72:
			yy_user_action();
			return 325;

		case 73:
			yy_user_action();
			return 326;

		case 74:
			yy_user_action();
			return 327;

		case 75:
			yy_user_action();
			return 328;

		case 76:
			yy_user_action();
			return 329;

		case 77:
			yy_user_action();
			return 330;

		case 78:
			yy_user_action();
			return 331;

		case 79:
			yy_user_action();
			return 332;

		case 80:
			yy_user_action();
			return 333;

		case 81:
			yy_user_action();
			return 334;

		case 82:
			yy_user_action();
			return 335;

		case 83:
			yy_user_action();
			return 336;

		case 84:
			yy_user_action();
			return 337;

		case 85:
			yy_user_action();
			return 338;

		case 86:
			yy_user_action();
			return 339;

		case 87:
			yy_user_action();
			return 340;

		case 88:
			yy_user_action();
			return 341;

		case 89:
			yy_user_action();
			return 342;

		case 90:
			yy_user_action();
			return 343;

		case 91:
			yy_user_action();
			TextValue((char *)yytext, yyleng);
			return 258;

		case 92:
			yy_user_action();
			TextValue((char *)yytext, yyleng);
			return 324;

		case 93:
			yy_user_action();
			CompileError(g_sourcePos, "bad token '%s'", yytext);
			return 257;

		case 94:
			yy_user_action();
			fwrite(yytext, yyleng, 1, yyout);
			continue;

		case YY_END_OF_BUFFER:
		{
			const int yy_amount_of_matched_text = (int)(yy_cp - yytext - 1);

			*yy_cp = yy_hold_char;
			if (!yy_current_buffer->yy_buffer_status)
			{
				yy_n_chars = yy_current_buffer->yy_n_chars;
				yy_current_buffer->yy_input_file = yyin;
				yy_current_buffer->yy_buffer_status = 1;
			}

			if (yy_c_buf_p <= &yy_current_buffer->yy_ch_buf[yy_n_chars])
			{

				yy_c_buf_p = &yytext[yy_amount_of_matched_text];
				yy_current_state = yy_get_previous_state();
				const int yy_next_state = yy_try_NUL_trans(yy_current_state);
				yy_bp = yytext;
				if (yy_next_state)
				{
					yy_cp = ++yy_c_buf_p;
					yy_current_state = yy_next_state;
					goto yy_match;
				}
				yy_cp = yy_c_buf_p;
				goto yy_find_action;
			}

			switch (yy_get_next_buffer())
			{
			case 1:
				yy_did_buffer_switch_on_eof = 0;
				yy_c_buf_p = yytext;
				yy_act = (yy_start - 1) / 2 + YY_STATE_EOF_BASE;
				goto do_action;

			case 0:
				yy_c_buf_p = &yytext[yy_amount_of_matched_text];
				yy_current_state = yy_get_previous_state();
				yy_cp = yy_c_buf_p;
				yy_bp = yytext;
				goto yy_match;

			case 2:
				yy_c_buf_p = &yy_current_buffer->yy_ch_buf[yy_n_chars];
				yy_current_state = yy_get_previous_state();
				yy_cp = yy_c_buf_p;
				yy_bp = yytext;
				goto yy_find_action;
			}
			continue;
		}

		case YY_STATE_EOF_BASE:
		case YY_STATE_EOF_BASE + 1:
		case YY_STATE_EOF_BASE + 2:
			return 0;

		default:
			yy_fatal_error("fatal flex scanner internal error--no action found");
			return 0;
		}
	}
}

#define V(k) (yyvsp[k].val)
#define P(k) (node_pos(yyvsp[k].pos))

static __forceinline void __yy_memcpy(char *to, char *from, int count)
{
	char *f = from;
	char *t = to;
	int i = count;
	while (i-- > 0)
		*t++ = *f++;
}

// jb_mp_s: 0x10222900
int yyparse()
{
	int yystate;
	int yyerrstatus;
	int yyn;
	int yytoken;
	int yylen;
	int yystacksize;
	stype_t yyval;

	short yyssa[YYINITDEPTH];
	short *yyss;
	short *yyssp;
	stype_t yyvsa[YYINITDEPTH];
	stype_t *yyvs;
	stype_t *yyvsp;

	yyss = yyssa;
	yyvs = yyvsa;
	yystacksize = YYINITDEPTH;
	yystate = 0;
	yyerrstatus = 0;
	yynerrs = 0;
	yychar = -2;

	yyssp = yyss - 1;
	yyvsp = yyvs;

yynewstate:
	*++yyssp = (short)yystate;

	if (yyssp >= &yyss[yystacksize - 1])
	{
		short *yyss1 = yyss;
		stype_t *yyvs1 = yyvs;
		const int yysize = (int)(yyssp - yyss + 1);

		if (yystacksize >= YYMAXDEPTH)
		{
			if (yychar)
			{
				if (yychar != 257)
				{
					CompileError(g_sourcePos != (uint32_t)-1 ? g_sourcePos : 0, "bad syntax");
				}
			}
			else
			{
				CompileError(g_sourcePos, "unexpected end of file found");
			}
			return 2;
		}

		yystacksize *= 2;
		if (yystacksize > YYMAXDEPTH)
		{
			yystacksize = YYMAXDEPTH;
		}

		yyss = (short *)alloca(sizeof(short) * yystacksize);
		__yy_memcpy((char *)yyss, (char *)yyss1, (int)(sizeof(short) * yysize));
		yyvs = (stype_t *)alloca(sizeof(stype_t) * yystacksize);
		__yy_memcpy((char *)yyvs, (char *)yyvs1, (int)(sizeof(stype_t) * yysize));

		yyssp = &yyss[yysize - 1];
		yyvsp = &yyvs[yysize - 1];

		if (yyssp >= &yyss[yystacksize - 1])
		{
			return 1;
		}
	}

	yyn = yypact[yystate];
	if (yyn == YYPACT_NINF)
	{
		goto yydefault;
	}

	if (yychar == -2)
	{
		yychar = yylex();
	}

	if (yychar > 0)
	{
		yytoken = (uint32_t)yychar > YYMAXUTOK ? YYUNDEFTOK : yytranslate[yychar];
	}
	else
	{
		yychar = 0;
		yytoken = 0;
	}

	yyn += yytoken;
	if ((uint32_t)yyn > YYLAST || yycheck[yyn] != yytoken)
	{
		goto yydefault;
	}

	yyn = yytable[yyn];
	if (yyn < 0)
	{
		if (yyn == YYTABLE_NINF)
		{
			goto yyerrlab;
		}
		yyn = -yyn;
		goto yyreduce;
	}
	if (!yyn)
	{
		goto yyerrlab;
	}
	if (yyn == YYFINAL)
	{
		return 0;
	}

	if (yychar)
	{
		yychar = -2;
	}
	*++yyvsp = yylval;
	if (yyerrstatus)
	{
		--yyerrstatus;
	}
	yystate = yyn;
	goto yynewstate;

yydefault:
	yyn = yydefact[yystate];
	if (!yyn)
	{
		goto yyerrlab;
	}

yyreduce:
	yylen = yyr2[yyn];
	if (yylen > 0)
	{
		yyval = yyvsp[1 - yylen];
	}

	switch (yyn)
	{
	case 1:
		yaccResult = node2_(V(-1), V(0));
		break;
	case 2:
		yaccResult = node1(ENUM_expression, V(0));
		break;
	case 3:
	case 4:
		yaccResult = node1(ENUM_statement, V(0));
		break;
	case 5:
		yyval.val = node2(ENUM_primitive_expression, V(0), P(0));
		break;
	case 6:
		yyval.val = node5(ENUM_bool_or, V(-2), V(0), P(-2), P(0), P(-1));
		yyval.pos = yyvsp[-1].pos;
		break;
	case 7:
		yyval.val = node5(ENUM_bool_and, V(-2), V(0), P(-2), P(0), P(-1));
		yyval.pos = yyvsp[-1].pos;
		break;
	case 8:
	case 9:
	case 10:
	case 11:
	case 12:
	case 13:
	case 14:
	case 15:
	case 16:
	case 17:
	case 18:
	case 19:
	case 20:
	case 21:
	case 22:
	case 23:
		yyval.val = node4(ENUM_binary, V(-2), V(0), node1_(OP_bit_or + yyn - 8), P(-1));
		yyval.pos = yyvsp[-1].pos;
		break;
	case 24:
		yyval.val = node2(ENUM_bool_not, V(0), P(0));
		break;
	case 25:
		yyval.val = node2(ENUM_bool_complement, V(0), P(0));
		break;
	case 26:
		yyval.val = node1(ENUM_expression, V(0));
		break;
	case 27:
	case 95:
	case 105:
	case 114:
		yyval.val = node0(ENUM_NOP);
		break;
	case 28:
	case 29:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = V(0);
		break;
	case 30:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = node3(ENUM_far_function, V(-2), V(0), P(-2));
		++scrCompilePub.far_function_count;
		break;
	case 31:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = node2(ENUM_local_function, V(0), P(0));
		break;
	case 32:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = node3(ENUM_far_function, V(-2), V(0), P(-2));
		yyval.pos = yyvsp[-1].pos;
		++scrCompilePub.far_function_count;
		break;
	case 33:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = node2(ENUM_local_function, V(0), P(-1));
		break;
	case 34:
	case 55:
		yyval.val = node2(ENUM_function, V(0), P(0));
		break;
	case 35:
		yyval.val = node2(ENUM_function_pointer, V(-2), P(-2));
		break;
	case 36:
		yyval.val = node2(ENUM_script_call, V(0), P(0));
		break;
	case 37:
		yyval.val = node3(ENUM_script_thread_call, V(0), P(-1), P(0));
		yyval.pos = yyvsp[0].pos;
		break;
	case 38:
		yyval.val = node3(ENUM_call, V(-3), V(-1), P(-2));
		yyval.pos = yyvsp[-2].pos;
		break;
	case 39:
		yyval.val = node5(ENUM_method, V(-4), V(-3), V(-1), P(-4), P(-2));
		yyval.pos = yyvsp[-2].pos;
		break;
	case 40:
		yyval.val = node2(ENUM_expression_list, V(-1), P(-2));
		break;
	case 41:
		yyval.val = node2(ENUM_integer, V(0), P(0));
		break;
	case 42:
		yyval.val = node2(ENUM_float, V(0), P(0));
		break;
	case 43:
		yyval.val = node2(ENUM_minus_integer, V(0), P(-1));
		break;
	case 44:
		yyval.val = node2(ENUM_minus_float, V(0), P(-1));
		break;
	case 45:
		yyval.val = node2(ENUM_string, V(0), P(0));
		break;
	case 46:
		yyval.val = node2(ENUM_istring, V(0), P(0));
		break;
	case 47:
		yyval.val = node1(ENUM_call_expression, V(0));
		break;
	case 48:
		yyval.val = node2(ENUM_variable, V(0), P(0));
		break;
	case 49:
		yyval.val = node1(ENUM_undefined, P(0));
		break;
	case 50:
		yyval.val = node1(ENUM_self, P(0));
		break;
	case 51:
		yyval.val = node1(ENUM_level, P(0));
		break;
	case 52:
		yyval.val = node1(ENUM_game, P(0));
		break;
	case 53:
		yyval.val = node1(ENUM_anim, P(0));
		break;
	case 54:
		yyval.val = node2(ENUM_size_field, V(-1), P(-1));
		yyval.pos = yyvsp[0].pos;
		break;
	case 56:
		yyval.val = node1(ENUM_empty_array, P(-1));
		break;
	case 57:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = node2(ENUM_animation, V(0), P(0));
		break;
	case 58:
		yyval.val = node1(ENUM_false, P(0));
		break;
	case 59:
		yyval.val = node1(ENUM_true, P(0));
		break;
	case 60:
		yyval.val = node1(ENUM_animtree, P(0));
		break;
	case 61:
		yyval.val = node3(ENUM_breakon, V(-4), V(-1), P(-3));
		break;
	case 62:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = node3(ENUM_field_variable, V(-2), V(0), P(-2));
		yyval.pos = yyvsp[0].pos;
		break;
	case 63:
		yyval.val = node4(ENUM_array_variable, V(-3), V(-1), P(-3), P(-1));
		yyval.pos = yyvsp[-2].pos;
		break;
	case 64:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = node2(ENUM_local_variable, V(0), P(0));
		break;
	case 65:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = node2(ENUM_object, V(0), P(-1));
		break;
	case 66:
		yyval.val = node2(ENUM_self_field, V(-2), P(-2));
		yyval.pos = yyvsp[0].pos;
		break;
	case 67:
		yyval.val = node4(ENUM_assignment, V(-2), V(0), P(-1), P(0));
		break;
	case 68:
		yyval.val = node2(ENUM_return, V(0), P(-1));
		break;
	case 69:
		yyval.val = node1(ENUM_return2, P(0));
		break;
	case 70:
		yyval.val = node3(ENUM_wait, V(0), P(0), P(-1));
		break;
	case 71:
		yyval.val = node2(ENUM_inc, V(-1), P(-1));
		break;
	case 72:
		yyval.val = node2(ENUM_dec, V(-1), P(-1));
		break;
	case 73:
		yyval.val = node4(ENUM_binary_equals, V(-2), V(0), node1_(OP_bit_or), P(-1));
		break;
	case 74:
		yyval.val = node4(ENUM_binary_equals, V(-2), V(0), node1_(OP_bit_ex_or), P(-1));
		break;
	case 75:
		yyval.val = node4(ENUM_binary_equals, V(-2), V(0), node1_(OP_bit_and), P(-1));
		break;
	case 76:
	case 77:
	case 78:
	case 79:
	case 80:
	case 81:
	case 82:
		yyval.val = node4(ENUM_binary_equals, V(-2), V(0), node1_(OP_shift_left + yyn - 76), P(-1));
		break;
	case 83:
		yyval.val = node4(ENUM_waittill, V(-4), V(-1), P(-4), P(-3));
		break;
	case 84:
		yyval.val = node4(ENUM_waittillmatch, V(-4), V(-1), P(-4), P(-3));
		break;
	case 85:
		yyval.val = node1(ENUM_waittillFrameEnd, P(0));
		break;
	case 86:
		yyval.val = node4(ENUM_notify, V(-4), V(-1), P(-4), P(-3));
		break;
	case 87:
		yyval.val = node4(ENUM_endon, V(-4), V(-1), P(-4), P(-1));
		break;
	case 88:
		yyval.val = node1(ENUM_break, P(0));
		break;
	case 89:
		yyval.val = node1(ENUM_continue, P(0));
		break;
	case 90:
		yyval.val = node1(ENUM_breakpoint, P(0));
		break;
	case 91:
		yyval.val = node2(ENUM_prof_begin, V(-1), P(-3));
		break;
	case 92:
		yyval.val = node2(ENUM_prof_end, V(-1), P(-3));
		break;
	case 93:
		yyval.val = node1(ENUM_call_expression_statement, V(0));
		break;
	case 98:
		yyval.val = node3(ENUM_statement_list, V(-1), P(-2), P(0));
		break;
	case 99:
		yyval.val = node4(ENUM_if, V(-2), V(0), P(-2), g_dummyVal);
		break;
	case 100:
		yyval.val = node7(ENUM_if_else, V(-4), V(-2), V(0), P(-4), P(-1), g_dummyVal, g_dummyVal);
		break;
	case 101:
		yyval.val = node5(ENUM_while, V(-2), V(0), P(-2), P(-4), g_dummyVal);
		break;
	case 102:
		yyval.val = node8(ENUM_for, V(-5), V(-4), V(-2), V(0), P(-4), P(-7), g_dummyVal, g_dummyVal);
		break;
	case 103:
		yyval.val = node3(ENUM_switch, V(-4), V(-1), P(-4));
		break;
	case 104:
		yyval.val = node3(ENUM_developer_statement_list, V(-1), P(-2), g_dummyVal);
		break;
	case 106:
		yyval.val = node3(ENUM_case, V(-1), P(-2), g_dummyVal);
		break;
	case 107:
		yyval.val = node2(ENUM_default, P(-1), g_dummyVal);
		break;
	case 109:
	case 129:
		yyval.val = append_node(V(-1), V(0));
		break;
	case 110:
	case 118:
	case 130:
	case 133:
		yyval.val = linked_list_end(node0(ENUM_NOP));
		break;
	case 111:
	case 123:
		yyval.val = prepend_node(node2_(V(0), P(0)), V(-2));
		break;
	case 112:
	case 124:
		yyval.val = prepend_node(node2_(V(0), P(0)), node0(ENUM_NOP));
		break;
	case 115:
	case 119:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = append_node(V(-2), node2_(V(0), P(0)));
		break;
	case 116:
		V(0).stringValue = LowerCase(V(0).stringValue);
		yyval.val = append_node(linked_list_end(node0(ENUM_NOP)), node2_(V(0), P(0)));
		break;
	case 120:
	case 122:
		yyval.val = append_node(linked_list_end(node0(ENUM_NOP)), node2_(V(0), P(0)));
		break;
	case 121:
		yyval.val = append_node(V(-2), node2_(V(0), P(0)));
		break;
	case 125:
		V(-6).stringValue = LowerCase(V(-6).stringValue);
		yyval.val = node6(ENUM_thread, V(-6), V(-4), V(-1), P(-6), P(0), g_dummyVal);
		break;
	case 126:
		yyval.val = node3(ENUM_usingtree, V(-2), P(-4), P(-2));
		break;
	case 127:
		yyval.val = node1(ENUM_begin_developer_thread, P(0));
		break;
	case 128:
		yyval.val = node1(ENUM_end_developer_thread, P(0));
		break;
	case 131:
		yyval.val = node2(ENUM_include, V(0), P(-1));
		++scrCompilePub.far_function_count;
		break;
	case 132:
		yyval.val = append_node(V(-2), V(-1));
		break;
	default:
		break;
	}

	yyvsp -= yylen;
	yyssp -= yylen;
	*++yyvsp = yyval;

	yyn = yyr1[yyn];
	yystate = yypgoto[yyn - YYNTOKENS] + *yyssp;
	if ((uint32_t)yystate <= YYLAST && yycheck[yystate] == *yyssp)
	{
		yystate = yytable[yystate];
	}
	else
	{
		yystate = yydefgoto[yyn - YYNTOKENS];
	}
	goto yynewstate;

yyerrlab:
	if (!yyerrstatus)
	{
		++yynerrs;
		if (yychar)
		{
			if (yychar != 257)
			{
				CompileError(g_sourcePos != (uint32_t)-1 ? g_sourcePos : 0, "bad syntax");
			}
		}
		else
		{
			CompileError(g_sourcePos, "unexpected end of file found");
		}
	}
	else if (yyerrstatus == 3)
	{

		if (!yychar)
		{
			return 1;
		}
		yychar = -2;
	}

	yyerrstatus = 3;
	while (1)
	{
		yyn = yypact[yystate];
		if (yyn != YYPACT_NINF && (uint32_t)(yyn + 1) <= YYLAST && yycheck[yyn + 1] == 1)
		{
			yyn = yytable[yyn + 1];
			if (yyn < 0)
			{
				if (yyn != YYTABLE_NINF)
				{
					yyn = -yyn;
					goto yyreduce;
				}
			}
			else if (yyn)
			{
				break;
			}
		}

		if (yyssp == yyss)
		{
			return 1;
		}
		--yyvsp;
		yystate = *--yyssp;
	}

	if (yyn == YYFINAL)
	{
		return 0;
	}

	*++yyvsp = yylval;
	yystate = yyn;
	goto yynewstate;
}

#undef V
#undef P

// jb_mp_s: 0x10223AA0
void ScriptParse(sval_u *parseData, unsigned char user)
{
	yy_buffer_state buffer_state;

	g_parse_user = user;
	g_out_pos = -1;
	g_sourcePos = 0;
	g_dummyVal.node = 0;
	yy_init = 1;
	buffer_state.yy_buf_size = YY_BUF_SIZE;
	buffer_state.yy_ch_buf = ch_buf;
	buffer_state.yy_is_our_buffer = 0;
	yy_init_buffer(&buffer_state, 0);
	yy_current_buffer = &buffer_state;
	yy_start = 3;
	yyparse();
	*parseData = yaccResult;
}
