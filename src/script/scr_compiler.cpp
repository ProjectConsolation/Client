#include <universal/q_shared.h>
#include "../qcommon/qcommon.h"

#include "scr_compiler.h"
#include "scr_host.h"
#include "scr_main.h"
#include "scr_parser.h"
#include "scr_vm.h"
#include "scr_animtree.h"
#include "scr_parsetree.h"
#include "scr_yacc.h"


#include <string>
#include <unordered_set>
#include "scr_variable.h"
#include <setjmp.h>
#include <universal/assertive.h>
#include <Windows.h>
#include <qcommon/threads.h>
#include <mutex>

static void SpecifyThread(sval_u val);

static void Scr_TransferBlock(scr_block_s *from, scr_block_s *to);

static void Scr_PushValue(VariableCompileValue *constValue);

static void Scr_PopValue();

static void Scr_MergeChildBlocks(scr_block_s **childBlocks, int childCount, scr_block_s *block);

static bool Scr_IsLastStatement(sval_u *node);

static void Scr_InitFromChildBlocks(scr_block_s **childBlocks, int childCount, scr_block_s *block);

static int Scr_GetUncacheType(int type);

static int Scr_GetCacheType(int type);

static int Scr_FindLocalVarIndex(uint32_t name, sval_u sourcePos, bool create, scr_block_s *block);

static int Scr_FindLocalVar(scr_block_s *block, int startIndex, uint32_t name);

static void Scr_EndDevScript(int type, char **savedPos);

static void Scr_CreateVector(VariableCompileValue *constValue, VariableValue *value);

static void Scr_CopyBlock(scr_block_s *from, scr_block_s **to);

static void Scr_CompileRemoveRefToString(uint32_t stringValue);

static void Scr_CheckMaxSwitchCases(int count);

static void Scr_CheckLocalVarsCount(int localVarsCount);

static void Scr_CalcLocalVarsWhileStatement(sval_u expr, sval_u stmt, scr_block_s *block, sval_u *whileStatBlock);

static void Scr_CalcLocalVarsWaittillStatement(sval_u exprlist, scr_block_s *block);

static void Scr_CalcLocalVarsVariableExpressionRef(sval_u expr, scr_block_s *block);

static void Scr_CalcLocalVarsThread(sval_u exprlist, sval_u stmtlist, sval_u *stmttblock);

static void Scr_CalcLocalVarsSwitchStatement(sval_u stmtlist, scr_block_s *block);

static void Scr_CalcLocalVarsStatementList(sval_u val, scr_block_s *block);

static void Scr_CalcLocalVarsStatement(sval_u val, scr_block_s *block);

static void Scr_CalcLocalVarsSafeSetVariableField(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void Scr_CalcLocalVarsIncStatement(sval_u expr, scr_block_s *block);

static void Scr_CalcLocalVarsIfStatement(sval_u stmt, scr_block_s *block, sval_u *ifStatBlock);

static void Scr_CalcLocalVarsIfElseStatement(sval_u stmt1, sval_u stmt2, scr_block_s *block, sval_u *ifStatBlock, sval_u *elseStatBlock);

static void Scr_CalcLocalVarsFormalParameterListInternal(sval_u *node, scr_block_s *block);

static void Scr_CalcLocalVarsFormalParameterList(sval_u exprlist, scr_block_s *block);

static void Scr_CalcLocalVarsForStatement(sval_u stmt1, sval_u expr, sval_u stmt2, sval_u stmt, scr_block_s *block, sval_u *forStatBlock, sval_u *forStatPostBlock);

static void Scr_CalcLocalVarsDeveloperStatementList(sval_u val, scr_block_s *block, sval_u *devStatBlock);

static void Scr_CalcLocalVarsBinaryEqualsOperatorExpression(sval_u expr, scr_block_s *block);

static void Scr_CalcLocalVarsAssignmentStatement(sval_u lhs, sval_u rhs, scr_block_s *block);

static void Scr_CalcLocalVarsArrayVariableRef(sval_u expr, scr_block_s *block);

static void Scr_CalcLocalVarsArrayPrimitiveExpressionRef(sval_u expr, scr_block_s *block);

static void Scr_BeginDevScript(int *type, char **savedPos);

static void Scr_AppendChildBlocks(scr_block_s **childBlocks, int childCount, scr_block_s *block);

static void Scr_AddContinueBlock(scr_block_s *block);

static void Scr_AddBreakBlock(scr_block_s *block);

static void LinkThread(uint32_t fileId, uint32_t fileCountId);

static bool IsUndefinedPrimitiveExpression(sval_u expr);

static bool IsUndefinedExpression(sval_u expr);

static void InitThread(int type);

static sval_u *GetSingleParameter(sval_u exprlist);

static void EvalUndefined(sval_u sourcePos, VariableCompileValue *constValue);

static void EvalString(uint32_t value, sval_u sourcePos, VariableCompileValue *constValue);

static bool EvalPrimitiveExpressionList(sval_u exprlist, sval_u sourcePos, VariableCompileValue *constValue);

static bool EvalPrimitiveExpression(sval_u expr, VariableCompileValue *constValue);

static void EvalInteger(int value, sval_u sourcePos, VariableCompileValue *constValue);

static void EvalIString(uint32_t value, sval_u sourcePos, VariableCompileValue *constValue);

static void EvalFloat(float value, sval_u sourcePos, VariableCompileValue *constValue);

static bool EvalExpression(sval_u expr, VariableCompileValue *constValue);

static bool EvalBinaryOperatorExpression(sval_u expr1, sval_u expr2, sval_u opcode, sval_u sourcePos, VariableCompileValue *constValue);

static void EmitWhileStatement(sval_u expr, sval_u stmt, sval_u sourcePos, sval_u whileSourcePos, scr_block_s *block, sval_u *whileStatBlock);

static void EmitWaittillmatchStatement(sval_u obj, sval_u exprlist, sval_u sourcePos, sval_u waitSourcePos, scr_block_s *block);

static void EmitWaittillStatement(sval_u obj, sval_u exprlist, sval_u sourcePos, sval_u waitSourcePos, scr_block_s *block);

static void EmitWaittillFrameEnd(sval_u sourcePos);

static void EmitWaitStatement(sval_u expr, sval_u sourcePos, sval_u waitSourcePos, scr_block_s *block);

static void EmitVariableExpressionRef(sval_u expr, scr_block_s *block);

static void EmitUnsignedShort(unsigned short value);

static void EmitThreadList(sval_u val);

static void EmitThreadInternal(sval_u val, sval_u sourcePos, sval_u endSourcePos, scr_block_s *block);

static void EmitThread(sval_u val);

static void EmitSwitchStatementList(sval_u val, bool lastStatement, uint32_t endSourcePos, scr_block_s *block);

static void EmitSwitchStatement(sval_u expr, sval_u stmtlist, sval_u sourcePos, bool lastStatement, uint32_t endSourcePos, scr_block_s *block);

static void EmitStatementList(sval_u val, bool lastStatement, uint32_t endSourcePos, scr_block_s *block);

static void EmitStatement(sval_u val, bool lastStatement, uint32_t endSourcePos, scr_block_s *block);

static void EmitSize(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void EmitShort(short value);

static void EmitSetVariableField(sval_u sourcePos);

static void EmitSelfObject(sval_u sourcePos);

static void EmitSelf(sval_u sourcePos);

static void EmitSafeSetWaittillVariableField(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void EmitSafeSetVariableField(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void EmitReturnStatement(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void EmitReturn(void);

static void EmitRemoveLocalVars(scr_block_s *block, scr_block_s *outerBlock);

static void EmitPrimitiveExpressionFieldObject(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void EmitPrimitiveExpression(sval_u expr, scr_block_s *block);

static void EmitPreFunctionCall(sval_u func_name);

static __forceinline void EmitPostScriptThreadPointer(sval_u expr, int param_count, bool bMethod, sval_u sourcePos, scr_block_s *block);

static void EmitPostScriptThreadCall(sval_u func_name, int param_count, bool bMethod, sval_u sourcePos, sval_u nameSourcePos, scr_block_s *block);

static void EmitPostScriptThread(sval_u func, int param_count, bool bMethod, sval_u sourcePos);

static void EmitPostScriptFunctionPointer(sval_u expr, int param_count, bool bMethod, sval_u nameSourcePos, sval_u sourcePos, scr_block_s *block);

static void EmitPostScriptFunctionCall(sval_u func_name, int param_count, bool bMethod, sval_u nameSourcePos, scr_block_s *block);

static void EmitPostScriptFunction(sval_u func, int param_count, bool bMethod, sval_u nameSourcePos, scr_block_s *block);

static void EmitPostFunctionCall(sval_u func_name, int param_count, bool bMethod, scr_block_s *block);

static void EmitVariableExpression(sval_u expr, scr_block_s *block);

static bool EmitOrEvalPrimitiveExpressionList(sval_u exprlist, sval_u sourcePos, VariableCompileValue *constValue, scr_block_s *block);

static bool EmitOrEvalPrimitiveExpression(sval_u expr, VariableCompileValue *constValue, scr_block_s *block);

static bool EmitOrEvalExpression(sval_u expr, VariableCompileValue *constValue, scr_block_s *block);

static bool EmitOrEvalBinaryOperatorExpression(sval_u expr1, sval_u expr2, sval_u opcode, sval_u sourcePos, VariableCompileValue *constValue, scr_block_s *block);

static void EmitObject(sval_u expr, sval_u sourcePos);

static void EmitNotifyStatement(sval_u obj, sval_u exprlist, sval_u sourcePos, sval_u notifySourcePos, scr_block_s *block);

static void EmitNormalThread(sval_u val, sval_u *stmttblock);

static void EmitNOP2(bool lastStatement, uint32_t endSourcePos, scr_block_s *block);

static void EmitMethod(sval_u expr, sval_u func_name, sval_u params, sval_u methodSourcePos, bool bStatement, scr_block_s *block);

static void EmitLocalVariableRef(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void EmitLevelObject(sval_u sourcePos);

static void EmitLevel(sval_u sourcePos);

static void EmitIncludeList(sval_u val);

static void EmitInclude(sval_u val);

static void EmitIncStatement(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void EmitIfStatement(sval_u expr, sval_u stmt, sval_u sourcePos, bool lastStatement, uint32_t endSourcePos, scr_block_s *block, sval_u *ifStatBlock);

static void EmitIfElseStatement(sval_u expr, sval_u stmt1, sval_u stmt2, sval_u sourcePos, sval_u elseSourcePos, bool lastStatement, uint32_t endSourcePos, scr_block_s *block, sval_u *ifStatBlock, sval_u *elseStatBlock);

static void EmitGetVector(const float *value, sval_u sourcePos);

static void EmitGetUndefined(sval_u sourcePos);

static void EmitGetString(uint32_t value, sval_u sourcePos);

static void EmitGetIString(uint32_t value, sval_u sourcePos);

static void EmitGetFunction(sval_u func, sval_u sourcePos);

static void EmitGetFloat(float value, sval_u sourcePos);

static void EmitGameRef(sval_u sourcePos);

static void EmitGame(sval_u sourcePos);

static void EmitFunction(sval_u func, sval_u sourcePos);

static void EmitFormalWaittillParameterListRefInternal(sval_u *node, scr_block_s *block);

static void EmitFormalParameterListInternal(sval_u *node, scr_block_s *block);

static void EmitFormalParameterList(sval_u exprlist, sval_u sourcePos, scr_block_s *block);

static void EmitForStatement(sval_u stmt1, sval_u expr, sval_u stmt2, sval_u stmt, sval_u sourcePos, sval_u forSourcePos, scr_block_s *block, sval_u *forStatBlock, sval_u *forStatPostBlock);

static void EmitFloat(float value);

static void EmitFieldVariableRef(sval_u expr, sval_u field, sval_u sourcePos, scr_block_s *block);

static void EmitFieldVariable(sval_u expr, sval_u field, sval_u sourcePos, scr_block_s *block);

static void EmitExpressionListFieldObject(sval_u exprlist, sval_u sourcePos, scr_block_s *block);

static int EmitExpressionList(sval_u exprlist, scr_block_s *block);

static void EmitExpressionFieldObject(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void EmitExpression(sval_u expr, scr_block_s *block);
static __forceinline void EmitExpressionInternal(sval_u expr, scr_block_s *block);

static void EmitEvalArrayRef(sval_u sourcePos, sval_u indexSourcePos);

static void EmitEvalArray(sval_u sourcePos, sval_u indexSourcePos);

static void EmitEndStatement(sval_u sourcePos, scr_block_s *block);

static void EmitEndOnStatement(sval_u obj, sval_u expr, sval_u sourcePos, sval_u exprSourcePos, scr_block_s *block);

static void EmitEnd();

static void EmitEmptyArray(sval_u sourcePos);

static void EmitDeveloperThread(sval_u val, sval_u *stmttblock);

static void EmitDeveloperStatementList(sval_u val, sval_u sourcePos, scr_block_s *block, sval_u *devStatBlock);

static void EmitDefaultStatement(sval_u sourcePos);

static void EmitDecTop();

static void EmitDecStatement(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void EmitCreateLocalVars(scr_block_s *block, sval_u sourcePos);

static void EmitContinueStatement(sval_u sourcePos, scr_block_s *block);

static bool EmitClearVariableExpression(sval_u expr, sval_u rhsSourcePos, scr_block_s *block);

static void EmitClearFieldVariable(sval_u expr, sval_u field, sval_u sourcePos, sval_u rhsSourcePos, scr_block_s *block);

static void EmitClearArrayVariable(sval_u expr, sval_u index, sval_u sourcePos, sval_u indexSourcePos, scr_block_s *block);

static void EmitClearArray(sval_u sourcePos, sval_u indexSourcePos);

static void EmitCastFieldObject(sval_u sourcePos);

static void EmitCastBool(sval_u sourcePos);

static void EmitCaseStatementInfo(uint32_t name, sval_u sourcePos);

static void EmitCaseStatement(sval_u expr, sval_u sourcePos);

static void EmitCanonicalStringConst(uint32_t stringValue);

static void EmitCanonicalString(uint32_t stringValue);

static void EmitCallExpressionStatement(sval_u expr, scr_block_s *block);

static void EmitCallExpressionFieldObject(sval_u expr, scr_block_s *block);

static void EmitCallExpression(sval_u expr, bool bStatement, scr_block_s *block);

static void EmitCallBuiltinOpcode(int param_count, sval_u sourcePos);

static void EmitCallBuiltinMethodOpcode(int param_count, sval_u sourcePos);

static void EmitCall(sval_u func_name, sval_u params, bool bStatement, scr_block_s *block);

static void EmitByte(byte value);

static void EmitBreakStatement(sval_u sourcePos, scr_block_s *block);

static void EmitBreakOn(sval_u expr, sval_u param, sval_u sourcePos);

static void EmitBoolOrExpression(sval_u expr1, sval_u expr2, sval_u expr1sourcePos, sval_u expr2sourcePos, scr_block_s *block);

static void EmitBoolNot(sval_u sourcePos);

static void EmitBoolComplement(sval_u sourcePos);

static void EmitBoolAndExpression(sval_u expr1, sval_u expr2, sval_u expr1sourcePos, sval_u expr2sourcePos, scr_block_s *block);

static void EmitBinaryEqualsOperatorExpression(sval_u lhs, sval_u rhs, sval_u opcode, sval_u sourcePos, scr_block_s *block);

static void EmitAssignmentStatement(sval_u lhs, sval_u rhs, sval_u sourcePos, sval_u rhsSourcePos, scr_block_s *block);

static void EmitArrayVariableRef(sval_u expr, sval_u index, sval_u sourcePos, sval_u indexSourcePos, scr_block_s *block);

static void EmitArrayVariable(sval_u expr, sval_u index, sval_u sourcePos, sval_u indexSourcePos, scr_block_s *block);

static void EmitArrayPrimitiveExpressionRef(sval_u expr, sval_u sourcePos, scr_block_s *block);

static void EmitAnimTree(sval_u sourcePos);

static void EmitAnimObject(sval_u sourcePos);

static void EmitAnim(sval_u sourcePos);

static void ConnectContinueStatements();

static void ConnectBreakStatements();

static void CompileTransferRefToString(uint32_t stringValue, unsigned char user);

static __forceinline void AddFilePrecache(uint32_t filename, uint32_t sourcePos, bool include);

static void AddExpressionListOpcodePos(sval_u exprlist);

void EmitStatement(sval_u val, bool lastStatement, uint32_t endSourcePos, scr_block_s *block);
void EmitOpcode(uint32_t op, int offset, int callType);
void Scr_CalcLocalVarsVariableExpressionRef(sval_u expr, scr_block_s *block);
void Scr_CalcLocalVarsDeveloperStatementList(sval_u val, scr_block_s *block, sval_u *devStatBlock);
void EmitExpression(sval_u expr, scr_block_s *block);
void Scr_CalcLocalVarsStatementList(sval_u val, scr_block_s *block);
void Scr_CalcLocalVarsStatement(sval_u val, scr_block_s *block);
bool EmitOrEvalPrimitiveExpression(sval_u expr, VariableCompileValue *constValue, scr_block_s *block);
bool EmitOrEvalExpression(sval_u expr, VariableCompileValue *constValue, scr_block_s *block);
bool EvalExpression(sval_u expr, VariableCompileValue *constValue);
void EmitStatementList(sval_u val, bool lastStatement, uint32_t endSourcePos, scr_block_s *block);
void EmitPrimitiveExpressionFieldObject(sval_u expr, sval_u sourcePos, scr_block_s *block);
void EmitVariableExpressionRef(sval_u expr, scr_block_s *block);
void EmitBreakOn(sval_u expr, sval_u param, sval_u sourcePos);
void EmitAnimation(sval_u anim, sval_u sourcePos);

enum
{
	MAX_VM_STACK_DEPTH = 0x20,
	MAX_VM_OPERAND_STACK = 0x800,
};

#undef GetObject

scrCompilePub_t scrCompilePub;
scrCompileGlob_t scrCompileGlob;

enum
{
	FUNC_SCOPE_LOCAL,
	FUNC_SCOPE_FAR
};

enum : __int32
{
	CALL_NONE = 0x0,
	CALL_BUILTIN = 0x1,
	CALL_THREAD = 0x2,
	CALL_FUNCTION = 0x3,
};

int CompareCaseInfo(const void *elem1, const void *elem2)
{
	if (*(intptr_t *)elem1 > *(intptr_t *)elem2)
	{
		return -1;
	}

	return *(intptr_t *)elem1 < *(intptr_t *)elem2;
}

int GetExpressionCount(sval_u exprlist)
{
	sval_u *node;
	int expr_count = 0;

	for (node = exprlist.node[0].node; node; node = node[1].node)
	{
		expr_count++;
	}

	return expr_count;
}

void Scr_CompileStatement(sval_u parseData)
{
	EmitStatement(parseData, false, 0, NULL);
	EmitOpcode(OP_abort, 0, CALL_NONE);
}

static bool Scr_IsLastStatement(sval_u *node)
{
	if (!node)
	{
		return true;
	}

	if (scrVarPub.developer_script)
	{
		return false;
	}

	while (node)
	{
		if (node[0].node[0].type != ENUM_developer_statement_list)
		{
			return false;
		}

		node = node[1].node;
	}

	return true;
}

static bool IsUndefinedPrimitiveExpression(sval_u expr)
{
	return expr.node[0].type == ENUM_undefined;
}

static void Scr_CalcLocalVarsArrayPrimitiveExpressionRef(sval_u expr, scr_block_s *block)
{
	if (expr.node[0].type != ENUM_variable)
	{
		return;
	}

	Scr_CalcLocalVarsVariableExpressionRef(expr.node[1], block);
}

static int Scr_GetUncacheType(int type)
{
	if (type == VAR_CODEPOS)
	{
		return BUILTIN_ANY;
	}

	iassert(type == VAR_DEVELOPER_CODEPOS);
	return BUILTIN_DEVELOPER_ONLY;
}

static int Scr_GetCacheType(int type)
{
	iassert(type == BUILTIN_ANY || type == BUILTIN_DEVELOPER_ONLY);

	return type != BUILTIN_ANY ? VAR_DEVELOPER_CODEPOS : VAR_CODEPOS;
}

static sval_u *GetSingleParameter(sval_u exprlist)
{
	if (exprlist.node[0].node == NULL)
	{
		return NULL;
	}

	if (exprlist.node[0].node[1].node != NULL)
	{
		return NULL;
	}

	return exprlist.node[0].node;
}

static int EmitExpressionList(sval_u exprlist, scr_block_s *block)
{
	sval_u *node;
	int expr_count = 0;

	for (node = exprlist.node[0].node; node; node = node[1].node)
	{
		EmitExpression(node[0].node[0], block);
		expr_count++;
	}

	return expr_count;
}

static void Scr_CalcLocalVarsArrayVariableRef(sval_u expr, scr_block_s *block)
{
	Scr_CalcLocalVarsArrayPrimitiveExpressionRef(expr, block);
}

static void Scr_PopValue()
{
	iassert(scrCompilePub.value_count);
	scrCompilePub.value_count--;
}

static void EvalIString(uint32_t value, sval_u sourcePos, VariableCompileValue *constValue)
{
	iassert(constValue);
	constValue->value.type = VAR_ISTRING;
	constValue->value.u.stringValue = value;
	constValue->sourcePos = sourcePos;
}

static void EvalString(uint32_t value, sval_u sourcePos, VariableCompileValue *constValue)
{
	iassert(constValue);
	constValue->value.type = VAR_STRING;
	constValue->value.u.stringValue = value;
	constValue->sourcePos = sourcePos;
}

// jb_mp_s: 0x10223D90
static void Scr_InitFromChildBlocks(scr_block_s **childBlocks, int childCount, scr_block_s *block)
{
	int localVarsCreateCount, childIndex, i;
	scr_block_s *childBlock;
	uint32_t name;

	if (!childCount)
	{
		return;
	}

	localVarsCreateCount = childBlocks[0]->localVarsPublicCount;

	for (childIndex = 1; childIndex < childCount; childIndex++)
	{
		childBlock = childBlocks[childIndex];

		if (childBlock->localVarsPublicCount < localVarsCreateCount)
		{
			localVarsCreateCount = childBlock->localVarsPublicCount;
		}
	}

	iassert(block->localVarsCreateCount <= localVarsCreateCount);
	iassert(localVarsCreateCount <= block->localVarsCount);

	block->localVarsCreateCount = localVarsCreateCount;

	for (i = 0; i < localVarsCreateCount; i++)
	{
		iassert(i < block->localVarsCount);

		if (!((1 << (i & 7)) & block->localVarsInitBits[i >> 3]))
		{
			name = block->localVars[i];

			for (childIndex = 0; childIndex < childCount; childIndex++)
			{
				childBlock = childBlocks[childIndex];

				iassert(localVarsCreateCount <= childBlock->localVarsPublicCount);
				iassert(i < childBlock->localVarsPublicCount);
				iassert(childBlock->localVars[i] == name);

				if (!((1 << (i & 7)) & childBlock->localVarsInitBits[i >> 3]))
				{
					goto out;
				}
			}

			block->localVarsInitBits[i >> 3] |= 1 << (i & 7);
		}

	out:
		;
	}
}

static int Scr_FindLocalVar(scr_block_s *block, int startIndex, uint32_t name)
{
	for (int i = startIndex; i < block->localVarsCount; i++)
	{
		if (block->localVars[i] == name)
		{
			return i;
		}
	}

	return -1;
}

static void EvalFloat(float value, sval_u sourcePos, VariableCompileValue *constValue)
{
	iassert(constValue);
	constValue->value.type = VAR_FLOAT;
	constValue->value.u.floatValue = value;
	constValue->sourcePos = sourcePos;
}

static void EvalInteger(int value, sval_u sourcePos, VariableCompileValue *constValue)
{
	iassert(constValue);
	constValue->value.type = VAR_INTEGER;
	constValue->value.u.intValue = value;
	constValue->sourcePos = sourcePos;
}

static void EvalUndefined(sval_u sourcePos, VariableCompileValue *constValue)
{
	iassert(constValue);
	constValue->value.type = VAR_UNDEFINED;
	constValue->sourcePos = sourcePos;
}

static bool IsUndefinedExpression(sval_u expr)
{
	if (expr.node[0].type == ENUM_primitive_expression)
	{
		if (IsUndefinedPrimitiveExpression(expr.node[1]))
		{
			return true;
		}
	}

	return false;
}

// jb_mp_s: 0x10223EE0
static void Scr_AppendChildBlocks(scr_block_s **childBlocks, int childCount, scr_block_s *block)
{
	uint32_t name;
	int childIndex, i;

	if (!childCount)
	{
		return;
	}

	if (block->abortLevel != SCR_ABORT_NONE)
	{
		return;
	}

	for (childIndex = 0; childIndex < childCount; childIndex++)
	{
		childBlocks[childIndex]->abortLevel = SCR_ABORT_NONE;
	}

	for (i = 0; i < childBlocks[0]->localVarsCount; i++)
	{
		name = childBlocks[0]->localVars[i];

		if (Scr_FindLocalVar(block, 0, name) >= 0)
		{
			continue;
		}

		for (childIndex = 1; childIndex < childCount; childIndex++)
		{
			if (Scr_FindLocalVar(childBlocks[childIndex], 0, name) < 0)
			{
				goto out;
			}
		}

		block->localVars[block->localVarsCount] = name;
		block->localVarsCount++;
	out:
		;
	}
}

static void AddExpressionListOpcodePos(sval_u exprlist)
{
	if (!Scr_IsDeveloper())
	{
		return;
	}

	for (sval_u *node = exprlist.node[0].node; node; node = node[1].node)
	{
		AddOpcodePos(node[0].node[1].sourcePosValue, SOURCE_TYPE_NONE);
	}
}

static void EmitGetUndefined(sval_u sourcePos)
{
	EmitOpcode(OP_GetUndefined, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void Scr_CompileRemoveRefToString(uint32_t stringValue)
{
	iassert(stringValue);

	if (scrCompileGlob.bConstRefCount)
	{
		return;
	}

	SL_RemoveRefToString(stringValue);
}

static __forceinline void AddFilePrecache(uint32_t filename, uint32_t sourcePos, bool include)
{
	iassert(scrCompileGlob.precachescriptList);

	SL_AddRefToString(filename);
	Scr_CompileRemoveRefToString(filename);

	scrCompileGlob.precachescriptList->filename = filename;
	scrCompileGlob.precachescriptList->sourcePos = sourcePos;
	scrCompileGlob.precachescriptList->include = include;

	scrCompileGlob.precachescriptList++;
}

static void CompileTransferRefToString(uint32_t stringValue, unsigned char user)
{
	iassert(stringValue);

	if (scrCompilePub.developer_statement == SCR_DEV_IGNORE)
	{
		Scr_CompileRemoveRefToString(stringValue);
		return;
	}

	if (scrCompileGlob.bConstRefCount)
	{
		SL_AddRefToString(stringValue);
	}

	SL_TransferRefToUser(stringValue, user);
}

static void EmitCaseStatementInfo(uint32_t name, sval_u sourcePos)
{
	CaseStatementInfo *newCaseStatement;

	if (scrCompilePub.developer_statement == SCR_DEV_IGNORE)
	{
		iassert(!scrVarPub.developer_script);
		return;
	}

	newCaseStatement = (CaseStatementInfo *)Hunk_AllocateTempMemoryHigh(sizeof(CaseStatementInfo), "EmitCaseStatementInfo");

	newCaseStatement->name = name;
	newCaseStatement->codePos = (char *)TempMalloc(0);
	newCaseStatement->sourcePos = sourcePos.sourcePosValue;
	newCaseStatement->next = scrCompileGlob.currentCaseStatement;

	scrCompileGlob.currentCaseStatement = newCaseStatement;
}

static void EmitDefaultStatement(sval_u sourcePos)
{
	EmitCaseStatementInfo(0, sourcePos);
}

static void ConnectContinueStatements()
{
	const char *codePos = (char *)TempMalloc(0);

	for (ContinueStatementInfo *statement = scrCompileGlob.currentContinueStatement; statement; statement = statement->next)
	{
		*(int *)statement->codePos = codePos - statement->nextCodePos;
	}
}

static void ConnectBreakStatements()
{
	iassert(!scrCompilePub.value_count);
	const char *codePos = (char *)TempMalloc(0);

	for (BreakStatementInfo *statement = scrCompileGlob.currentBreakStatement; statement; statement = statement->next)
	{
		*(int *)statement->codePos = codePos - statement->nextCodePos;
	}
}

// jb_mp_s: 0x102240F0
static void Scr_BeginDevScript(int *type, char **savedPos)
{
	if (scrCompilePub.developer_statement != SCR_DEV_NO)
	{
		*type = BUILTIN_ANY;
		return;
	}

	if (scrVarPub.developer_script)
	{
		scrCompilePub.developer_statement = SCR_DEV_YES;
		*type = BUILTIN_DEVELOPER_ONLY;
		return;
	}

	*savedPos = (char *)TempMalloc(0);
	scrCompilePub.developer_statement = SCR_DEV_IGNORE;
	*type = BUILTIN_DEVELOPER_ONLY;
}

void __cdecl Scr_RegisterFunction(uintptr_t func, const char *name)
{
	if (scrCompilePub.func_table_size == SCR_FUNC_TABLE_SIZE)
	{
		Com_Error(ERR_DROP, "\x15" "SCR_FUNC_TABLE_SIZE exceeded");
	}

	scrCompilePub.func_table[scrCompilePub.func_table_size] = func;

	scrVmDebugPub.func_table[scrCompilePub.func_table_size].breakpointCount = 0;
	scrVmDebugPub.func_table[scrCompilePub.func_table_size].name = name;

	scrCompilePub.func_table_size++;

}

// jb_mp_s: 0x10226610
static uint16_t AddFunction(uintptr_t func, const char *name)
{
	for (int i = 0; i < scrCompilePub.func_table_size; i++)
	{
		if (scrCompilePub.func_table[i] == func)
		{
			return (uint16_t)i;
		}
	}

	Scr_RegisterFunction(func, name);
	return (uint16_t)(scrCompilePub.func_table_size - 1);
}

static void Scr_CopyBlock(scr_block_s *from, scr_block_s **to)
{
	if (*to == NULL)
	{

		*to = (scr_block_s*)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s), "Scr_CopyBlock");
	}

	**to = *from;
	to[0]->localVarsPublicCount = 0;
}

static void Scr_CheckLocalVarsCount(int localVarsCount)
{
	if (localVarsCount < LOCAL_VAR_STACK_SIZE)
	{
		return;
	}

	Com_Error(ERR_DROP, "LOCAL_VAR_STACK_SIZE exceeded");
}

static void Scr_CheckMaxSwitchCases(int count)
{
	if (count < MAX_SWITCH_CASES)
	{
		return;
	}

	Com_Error(ERR_DROP, "MAX_SWITCH_CASES exceeded");
}

static void EmitByte(byte value)
{
	scrCompileGlob.codePos = (byte *)TempMalloc(sizeof(byte));
	*(byte *)scrCompileGlob.codePos = value;
}

static void EmitInclude(sval_u val)
{
	iassert(val.node[0].type == ENUM_include);

	uint32_t filename = Scr_CreateCanonicalFilename(SL_ConvertToString(val.node[1].stringValue));
	Scr_CompileRemoveRefToString(val.node[1].stringValue);

	AddFilePrecache(filename, val.node[2].sourcePosValue, true);
}

static void Scr_AddContinueBlock(scr_block_s *block)
{
	if (block->abortLevel)
	{
		return;
	}

	if (!scrCompileGlob.continueChildBlocks || scrCompilePub.developer_statement == SCR_DEV_IGNORE)
	{
		return;
	}

	Scr_CheckMaxSwitchCases(*scrCompileGlob.continueChildCount);

	scrCompileGlob.continueChildBlocks[*scrCompileGlob.continueChildCount] = block;
	(*scrCompileGlob.continueChildCount)++;
}

static void Scr_AddBreakBlock(scr_block_s *block)
{
	if (block->abortLevel)
	{
		return;
	}

	if (!scrCompileGlob.breakChildBlocks || scrCompilePub.developer_statement == SCR_DEV_IGNORE)
	{
		return;
	}

	Scr_CheckMaxSwitchCases(*scrCompileGlob.breakChildCount);

	scrCompileGlob.breakChildBlocks[*scrCompileGlob.breakChildCount] = block;
	(*scrCompileGlob.breakChildCount)++;
}

static void Scr_EndDevScript(int type, char **savedPos)
{
	if (type != BUILTIN_DEVELOPER_ONLY)
	{
		return;
	}

	iassert(type == BUILTIN_DEVELOPER_ONLY);
	scrCompilePub.developer_statement = SCR_DEV_NO;

	if (scrVarPub.developer_script)
	{
		return;
	}

	TempMemorySetPos(*savedPos);
}

// jb_mp_s: 0x10227400
static void Scr_TransferBlock(scr_block_s *from, scr_block_s *to)
{
	uint32_t name;
	int i, j;

	iassert(to->localVarsPublicCount <= from->localVarsCount);

	for (i = 0; i < to->localVarsPublicCount || i < from->localVarsCreateCount; i++)
	{
		name = from->localVars[i];
		j = Scr_FindLocalVar(to, i, name);

		if (j < 0)
		{
			j = to->localVarsCount;

			Scr_CheckLocalVarsCount(j);
			to->localVarsCount++;
		}

		iassert(to->localVarsPublicCount <= from->localVarsCount);

		if (j >= to->localVarsPublicCount)
		{
			to->localVarsPublicCount++;
		}

		while (j > i)
		{
			to->localVars[j] = to->localVars[j - 1];
			j--;
		}

		to->localVars[i] = name;

		if ((1 << (i & 7)) & from->localVarsInitBits[i >> 3])
		{
			to->localVarsInitBits[i >> 3] |= 1 << (i & 7);
		}
	}

	iassert(from->localVarsCreateCount <= to->localVarsPublicCount);

	to->localVarsCreateCount = from->localVarsCreateCount;
	to->abortLevel = SCR_ABORT_NONE;
}

// jb_mp_s: 0x10227500
static void Scr_MergeChildBlocks(scr_block_s **childBlocks, int childCount, scr_block_s *block)
{
	scr_block_s *childBlock;
	uint32_t name;
	int childIndex, i, j;

	if (!childCount)
	{
		return;
	}

	if (block->abortLevel != SCR_ABORT_NONE)
	{
		return;
	}

	for (childIndex = 0; childIndex < childCount; childIndex++)
	{
		childBlock = childBlocks[childIndex];

		iassert(!childBlock->localVarsPublicCount);
		childBlock->localVarsPublicCount = block->localVarsCount;

		for (i = 0; i < block->localVarsCount; i++)
		{
			name = block->localVars[i];
			j = Scr_FindLocalVar(childBlock, i, name);

			if (j < 0)
			{
				j = childBlock->localVarsCount;

				Scr_CheckLocalVarsCount(j);
				childBlock->localVarsCount++;
			}

			while (j > i)
			{
				childBlock->localVars[j] = childBlock->localVars[j - 1];
				j--;
			}

			childBlock->localVars[i] = name;
		}
	}
}

static __forceinline void Scr_RegisterLocalVarInternal(uint32_t name, sval_u sourcePos, scr_block_s *block)
{
	if (block->abortLevel != SCR_ABORT_NONE)
	{
		return;
	}

	for (int i = 0; i < block->localVarsCount; i++)
	{
		if (block->localVars[i] == name)
		{
			return;
		}
	}

	iassert(name);

	Scr_CheckLocalVarsCount(block->localVarsCount);

	block->localVars[block->localVarsCount] = name;

	block->localVarsCount++;
}

__declspec(noinline) void Scr_RegisterLocalVar(uint32_t name, sval_u sourcePos, scr_block_s *block)
{
	Scr_RegisterLocalVarInternal(name, sourcePos, block);
}

void EmitCodepos(const char *pos)
{
	scrCompileGlob.codePos = (byte *)TempMallocAlignStrict(sizeof(const char *));
	*(const char **)scrCompileGlob.codePos = pos;
}

static void EmitFloat(float value)
{
	scrCompileGlob.codePos = (byte *)TempMallocAlignStrict(sizeof(float));
	*(float *)scrCompileGlob.codePos = value;
}

static void EmitUnsignedShort(unsigned short value)
{
	scrCompileGlob.codePos = (byte *)TempMallocAlignStrict(sizeof(unsigned short));
	*(unsigned short *)scrCompileGlob.codePos = value;
}

static void EmitShort(short value)
{
	scrCompileGlob.codePos = (byte *)TempMallocAlignStrict(sizeof(short));
	*(short *)scrCompileGlob.codePos = value;
}

static void EmitCanonicalString(uint32_t stringValue)
{
	iassert(stringValue);
	scrCompileGlob.codePos = (byte *)TempMallocAlignStrict(sizeof(unsigned short));

	if (scrCompilePub.developer_statement == SCR_DEV_IGNORE)
	{
		iassert(!scrVarPub.developer_script);
		Scr_CompileRemoveRefToString(stringValue);
		return;
	}
	else
	{
		if (scrCompileGlob.bConstRefCount)
		{
			SL_AddRefToString(stringValue);
		}

		const uint32_t canonicalString = SL_TransferToCanonicalString(stringValue);
		scrVarPub.checksum *= 31;
		scrVarPub.checksum += canonicalString;
		*(unsigned short *)scrCompileGlob.codePos = canonicalString;
	}
}

static void EmitIncludeList(sval_u val)
{
	for (sval_u *node = val.node[0].node[1].node; node; node = node[1].node)
	{
		EmitInclude(node[0]);
	}
}

static void Scr_CalcLocalVarsDeveloperStatementList(sval_u val, scr_block_s *block, sval_u *devStatBlock)
{
	Scr_CopyBlock(block, &devStatBlock->block);
	Scr_CalcLocalVarsStatementList(val, devStatBlock->block);
	Scr_MergeChildBlocks(&devStatBlock->block, 1, block);
}

// jb_mp_s: 0x10227D10
static void Scr_CalcLocalVarsSwitchStatement(sval_u stmtlist, scr_block_s *block)
{
	int childCount, breakChildCount;
	int abortLevel = SCR_ABORT_RETURN;
	bool hasDefault;
	scr_block_s *currentBlock;
	int *oldBreakChildCount;
	scr_block_s **oldBreakChildBlocks, **breakChildBlocks, **childBlocks;
	sval_u *node;

	oldBreakChildBlocks = scrCompileGlob.breakChildBlocks;
	oldBreakChildCount = scrCompileGlob.breakChildCount;

	breakChildCount = 0;

	breakChildBlocks = (scr_block_s **)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s **) * MAX_SWITCH_CASES, "Scr_CalcLocalVarsSwitchStatement");

	scrCompileGlob.breakChildBlocks = breakChildBlocks;
	scrCompileGlob.breakChildCount = &breakChildCount;

	childCount = 0;
	currentBlock = NULL;

	hasDefault = false;

	childBlocks = (scr_block_s **)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s **) * MAX_SWITCH_CASES, "Scr_CalcLocalVarsSwitchStatement");

	for (node = stmtlist.node[0].node[1].node; node; node = node[1].node)
	{
		if (node[0].node[0].type == ENUM_case || node[0].node[0].type == ENUM_default)
		{
			currentBlock = NULL;
			Scr_CopyBlock(block, &currentBlock);

			if (node[0].node[0].type == ENUM_case)
			{
				node[0].node[3].block = currentBlock;
			}
			else
			{
				node[0].node[2].block = currentBlock;
				hasDefault = true;
			}
		}
		else if (currentBlock)
		{
			Scr_CalcLocalVarsStatement(node[0], currentBlock);

			if (currentBlock->abortLevel != SCR_ABORT_NONE)
			{
				if (currentBlock->abortLevel == SCR_ABORT_BREAK)
				{
					currentBlock->abortLevel = SCR_ABORT_NONE;
					abortLevel = SCR_ABORT_NONE;

					Scr_CheckMaxSwitchCases(childCount);

					childBlocks[childCount] = currentBlock;
					childCount++;
				}
				else if (currentBlock->abortLevel <= abortLevel)
				{
					abortLevel = currentBlock->abortLevel;
				}

				currentBlock = NULL;
			}
		}
	}

	if (hasDefault)
	{
		if (currentBlock)
		{
			Scr_AddBreakBlock(currentBlock);
			Scr_CheckMaxSwitchCases(childCount);

			childBlocks[childCount] = currentBlock;
			childCount++;
		}

		if (block->abortLevel == SCR_ABORT_NONE)
		{
			block->abortLevel = abortLevel;
		}

		Scr_AppendChildBlocks(breakChildBlocks, breakChildCount, block);
		Scr_MergeChildBlocks(childBlocks, childCount, block);
	}

	scrCompileGlob.breakChildBlocks = oldBreakChildBlocks;
	scrCompileGlob.breakChildCount = oldBreakChildCount;
}

// jb_mp_s: 0x10228140
static void Scr_CalcLocalVarsIfElseStatement(sval_u stmt1, sval_u stmt2, scr_block_s *block, sval_u *ifStatBlock, sval_u *elseStatBlock)
{
	int childCount = 0, abortLevel = SCR_ABORT_RETURN;
	scr_block_s *childBlocks[2];

	Scr_CopyBlock(block, &ifStatBlock->block);
	Scr_CalcLocalVarsStatement(stmt1, ifStatBlock->block);

	if (ifStatBlock->node[0].intValue <= SCR_ABORT_MAX)
	{
		abortLevel = ifStatBlock->node[0].intValue;

		if (abortLevel == SCR_ABORT_NONE)
		{
			childBlocks[0] = ifStatBlock->block;
			childCount = 1;
		}
	}

	Scr_CopyBlock(block, &elseStatBlock->block);
	Scr_CalcLocalVarsStatement(stmt2, elseStatBlock->block);

	if (elseStatBlock->node[0].intValue <= abortLevel)
	{
		abortLevel = elseStatBlock->node[0].intValue;

		if (abortLevel == SCR_ABORT_NONE)
		{
			childBlocks[childCount] = elseStatBlock->block;
			childCount++;
		}
	}

	if (block->abortLevel == SCR_ABORT_NONE)
	{
		block->abortLevel = abortLevel;
	}

	Scr_AppendChildBlocks(childBlocks, childCount, block);
	Scr_MergeChildBlocks(childBlocks, childCount, block);
}

static void Scr_CalcLocalVarsIfStatement(sval_u stmt, scr_block_s *block, sval_u *ifStatBlock)
{
	Scr_CopyBlock(block, &ifStatBlock->block);
	Scr_CalcLocalVarsStatement(stmt, ifStatBlock->block);
	Scr_MergeChildBlocks(&ifStatBlock->block, 1, block);
}

static void EmitGetVector(const float *value, sval_u sourcePos)
{
	EmitOpcode(OP_GetVector, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);

	for (int i = 0; i < 3; i++)
	{
		EmitFloat(value[i]);
	}

	RemoveRefToVector(value);
}

static void EmitGetIString(uint32_t value, sval_u sourcePos)
{
	EmitOpcode(OP_GetIString, 1, CALL_NONE);
	AddOpcodePos(sourcePos.stringValue, SOURCE_TYPE_BREAKPOINT);

	EmitShort(value);
	CompileTransferRefToString(value, 1);
}

static void EmitGetString(uint32_t value, sval_u sourcePos)
{
	EmitOpcode(OP_GetString, 1, CALL_NONE);
	AddOpcodePos(sourcePos.stringValue, 1);

	EmitShort(value);
	CompileTransferRefToString(value, 1);
}

static void Scr_CalcLocalVarsSafeSetVariableField(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	Scr_RegisterLocalVar(expr.idValue, sourcePos, block);
}

static void EmitGetFloat(float value, sval_u sourcePos)
{
	EmitOpcode(OP_GetFloat, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
	EmitFloat(value);
}

__declspec(noinline) void EmitGetInteger(int value, sval_u sourcePos)
{
	if (value >= 0)
	{
		if (!value)
		{
			EmitOpcode(OP_GetZero, 1, 0);
			AddOpcodePos(sourcePos.stringValue, 1);
			return;
		}
		if (value < 256)
		{
			EmitOpcode(OP_GetByte, 1, 0);
			AddOpcodePos(sourcePos.stringValue, 1);
			EmitByte(value);
			return;
		}
		if (value < 0x10000)
		{
			EmitOpcode(OP_GetUnsignedShort, 1, 0);
			AddOpcodePos(sourcePos.stringValue, 1);
			EmitShort(value);
			return;
		}
	}
	else
	{
		if (value > -256)
		{
			EmitOpcode(OP_GetNegByte, 1, 0);
			AddOpcodePos(sourcePos.stringValue, 1);
			EmitByte(-value);
			return;
		}
		if (value > -65536)
		{
			EmitOpcode(OP_GetNegUnsignedShort, 1, 0);
			AddOpcodePos(sourcePos.stringValue, 1);
			EmitShort(-value);
			return;
		}
	}

	EmitOpcode(OP_GetInteger, 1, 0);
	AddOpcodePos(sourcePos.stringValue, 1);
	scrCompileGlob.codePos = (byte *)TempMallocAlignStrict(sizeof(int64_t));
	*(int64_t *)scrCompileGlob.codePos = value;
}

static void EmitCanonicalStringConst(uint32_t stringValue)
{
	bool bConstRefCount = scrCompileGlob.bConstRefCount;
	scrCompileGlob.bConstRefCount = true;

	EmitCanonicalString(stringValue);
	scrCompileGlob.bConstRefCount = bConstRefCount;
}

static __forceinline void Scr_CalcLocalVarsFormalParameter(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	Scr_RegisterLocalVarInternal(expr.idValue, sourcePos, block);
}

static void Scr_CalcLocalVarsFormalParameterListInternal(sval_u *node, scr_block_s *block)
{
	while (1)
	{
		node = node[1].node;

		if (!node)
		{
			break;
		}

		Scr_CalcLocalVarsFormalParameter(node[0].node[0], node[0].node[1], block);
	}
}

static __forceinline void Scr_CalcLocalVarsVariableExpressionRefInternal(sval_u expr, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_local_variable:
		Scr_CalcLocalVarsSafeSetVariableField(expr.node[1], expr.node[2], block);
		break;

	case ENUM_array_variable:
		Scr_CalcLocalVarsArrayVariableRef(expr.node[1], block);
		break;
	}
}

static __declspec(noinline) void Scr_CalcLocalVarsVariableExpressionRef(sval_u expr, scr_block_s *block)
{
	Scr_CalcLocalVarsVariableExpressionRefInternal(expr, block);
}

static void Scr_CalcLocalVarsBinaryEqualsOperatorExpression(sval_u expr, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_local_variable:
		Scr_CalcLocalVarsFormalParameter(expr.node[1], expr.node[2], block);
		break;

	case ENUM_array_variable:
		Scr_CalcLocalVarsArrayVariableRef(expr.node[1], block);
		break;
	}
}

__declspec(noinline) void EmitValue(VariableCompileValue *constValue)
{
	switch (constValue->value.type)
	{
	case VAR_UNDEFINED:
		EmitGetUndefined(constValue->sourcePos);
		break;

	case VAR_INTEGER:
		EmitGetInteger(constValue->value.u.intValue, constValue->sourcePos);
		break;

	case VAR_FLOAT:
		EmitGetFloat(constValue->value.u.floatValue, constValue->sourcePos);
		break;

	case VAR_STRING:
		EmitGetString(constValue->value.u.stringValue, constValue->sourcePos);
		break;

	case VAR_ISTRING:
		EmitGetIString(constValue->value.u.stringValue, constValue->sourcePos);
		break;

	case VAR_VECTOR:
		EmitGetVector(constValue->value.u.vectorValue, constValue->sourcePos);
		break;

	default:
		break;
	}
}

static __forceinline bool EmitOpcode_Merge(uint32_t op)
{
	uint32_t index;

	switch (op)
	{
	case OP_EvalArray:
		if (*scrCompilePub.opcodePos == OP_EvalLocalVariableCached)
		{
			RemoveOpcodePos();
			*scrCompilePub.opcodePos = OP_EvalLocalArrayCached;
			return true;
		}

		index = *scrCompilePub.opcodePos - OP_EvalLocalVariableCached0;

		if (index > 5)
			return false;

		RemoveOpcodePos();
		*scrCompilePub.opcodePos = OP_EvalLocalArrayCached;
		EmitByte(index);
		return true;

	case OP_EvalArrayRef:
		if (*scrCompilePub.opcodePos == OP_EvalLocalVariableRefCached)
		{
			RemoveOpcodePos();
			*scrCompilePub.opcodePos = OP_EvalLocalArrayRefCached;
			return true;
		}

		if (*scrCompilePub.opcodePos == OP_EvalLocalVariableRefCached0)
		{
			RemoveOpcodePos();
			*scrCompilePub.opcodePos = OP_EvalLocalArrayRefCached0;
			return true;
		}

		return false;

	case OP_EvalFieldVariable:
		if (*scrCompilePub.opcodePos == OP_GetSelfObject)
		{
			*scrCompilePub.opcodePos = OP_EvalSelfFieldVariable;
			return true;
		}

		if (*scrCompilePub.opcodePos == OP_GetLevelObject)
		{
			*scrCompilePub.opcodePos = OP_EvalLevelFieldVariable;
			return true;
		}

		if (*scrCompilePub.opcodePos != OP_GetAnimObject)
			return false;

		*scrCompilePub.opcodePos = OP_EvalAnimFieldVariable;
		return true;

	case OP_EvalFieldVariableRef:
		if (*scrCompilePub.opcodePos == OP_GetSelfObject)
		{
			*scrCompilePub.opcodePos = OP_EvalSelfFieldVariableRef;
			return true;
		}

		if (*scrCompilePub.opcodePos == OP_GetLevelObject)
		{
			*scrCompilePub.opcodePos = OP_EvalLevelFieldVariableRef;
			return true;
		}

		if (*scrCompilePub.opcodePos != OP_GetAnimObject)
			return false;

		*scrCompilePub.opcodePos = OP_EvalAnimFieldVariableRef;
		return true;

	case OP_SafeSetVariableFieldCached0:
		if (*scrCompilePub.opcodePos != OP_CreateLocalVariable)
			return false;

		*scrCompilePub.opcodePos = OP_SafeCreateVariableFieldCached;
		return true;

	case OP_SetVariableField:
		if (*scrCompilePub.opcodePos == OP_EvalLocalVariableRefCached)
		{
			RemoveOpcodePos();
			*scrCompilePub.opcodePos = OP_SetLocalVariableFieldCached;
			return true;
		}

		if (*scrCompilePub.opcodePos == OP_EvalLocalVariableRefCached0)
		{
			RemoveOpcodePos();
			*scrCompilePub.opcodePos = OP_SetLocalVariableFieldCached0;
			return true;
		}

		if (*scrCompilePub.opcodePos == OP_EvalSelfFieldVariableRef)
		{
			RemoveOpcodePos();
			*scrCompilePub.opcodePos = OP_SetSelfFieldVariableField;
			return true;
		}

		if (*scrCompilePub.opcodePos == OP_EvalLevelFieldVariableRef)
		{
			RemoveOpcodePos();
			*scrCompilePub.opcodePos = OP_SetLevelFieldVariableField;
			return true;
		}

		if (*scrCompilePub.opcodePos != OP_EvalAnimFieldVariableRef)
			return false;

		RemoveOpcodePos();
		*scrCompilePub.opcodePos = OP_SetAnimFieldVariableField;
		return true;

	case OP_ScriptFunctionCall:
		if (*scrCompilePub.opcodePos != OP_PreScriptCall)
			return false;

		RemoveOpcodePos();
		*scrCompilePub.opcodePos = OP_ScriptFunctionCall2;
		return true;

	case OP_ScriptMethodCall:
		if (*scrCompilePub.opcodePos != OP_GetSelf)
			return false;

		RemoveOpcodePos();
		*scrCompilePub.opcodePos = OP_ScriptFunctionCall;
		iassert(scrCompileGlob.prevOpcodePos);

		if (*scrCompileGlob.prevOpcodePos != OP_PreScriptCall)
		{
			return true;
		}

		iassert(scrCompilePub.opcodePos == (byte *)TempMalloc(0) - 1);
		TempMemorySetPos((char *)scrCompilePub.opcodePos);
		--scrCompilePub.opcodePos;
		scrCompileGlob.prevOpcodePos = NULL;
		scrCompilePub.allowedBreakpoint = scrCompileGlob.prevCumulOffset == 0;
		scrCompileGlob.codePos = scrCompilePub.opcodePos;
		*scrCompilePub.opcodePos = OP_ScriptFunctionCall2;
		return true;

	case OP_ScriptMethodThreadCall:
		if (*scrCompilePub.opcodePos != OP_GetSelf)
			return false;

		RemoveOpcodePos();
		*scrCompilePub.opcodePos = OP_ScriptThreadCall;
		return true;

	case OP_CastFieldObject:
		if (*scrCompilePub.opcodePos == OP_EvalLocalVariableCached)
		{
			*scrCompilePub.opcodePos = OP_EvalLocalVariableObjectCached;
			return true;
		}

		index = *scrCompilePub.opcodePos - OP_EvalLocalVariableCached0;

		if (index > 5)
			return false;

		*scrCompilePub.opcodePos = OP_EvalLocalVariableObjectCached;
		EmitByte(index);
		return true;

	case OP_JumpOnFalse:
		if (*scrCompilePub.opcodePos != OP_BoolNot)
			return false;

		RemoveOpcodePos();
		*scrCompilePub.opcodePos = OP_JumpOnTrue;
		return true;
	default:
		return false;
	}
}

// jb_mp_s: 0x10224840
void EmitOpcode(uint32_t op, int offset, int callType)
{
	int value_count, valueIndex;
	bool allowedBreakpoint;

	if (scrCompilePub.value_count)
	{
		value_count = scrCompilePub.value_count;
		scrCompilePub.value_count = 0;

		for (valueIndex = 0; valueIndex < value_count; valueIndex++)
		{
			EmitValue(&scrCompileGlob.value_start[valueIndex]);
		}
	}

	allowedBreakpoint = scrCompileGlob.cumulOffset == 0;
	scrCompileGlob.cumulOffset += offset;

	if (scrCompileGlob.maxOffset < scrCompileGlob.cumulOffset)
	{
		scrCompileGlob.maxOffset = scrCompileGlob.cumulOffset;
	}

	if (callType != CALL_NONE && scrCompileGlob.maxCallOffset < scrCompileGlob.cumulOffset)
	{
		scrCompileGlob.maxCallOffset = scrCompileGlob.cumulOffset;
	}

	scrVarPub.checksum *= 31;
	scrVarPub.checksum += op;

	if (scrCompilePub.opcodePos)
	{
		scrCompileGlob.codePos = scrCompilePub.opcodePos;

		if (EmitOpcode_Merge(op))
		{
			return;
		}
	}

	scrCompilePub.allowedBreakpoint = allowedBreakpoint;
	scrCompileGlob.prevOpcodePos = scrCompilePub.opcodePos;
	scrCompilePub.opcodePos = (byte *)TempMalloc(sizeof(byte));
	scrCompileGlob.codePos = scrCompilePub.opcodePos;
	*scrCompilePub.opcodePos = op;
}

static void Scr_CalcLocalVarsFormalParameterList(sval_u exprlist, scr_block_s *block)
{
	Scr_CalcLocalVarsFormalParameterListInternal(exprlist.node[0].node, block);
}

static void Scr_CalcLocalVarsWaittillStatement(sval_u exprlist, scr_block_s *block)
{
	Scr_CalcLocalVarsFormalParameterListInternal(exprlist.node[0].node[1].node, block);
}

static void Scr_CalcLocalVarsIncStatement(sval_u expr, scr_block_s *block)
{
	if (expr.node[0].type == ENUM_local_variable)
	{
		Scr_CalcLocalVarsFormalParameter(expr.node[1], expr.node[2], block);
	}
	else if (expr.node[0].type == ENUM_array_variable)
	{
		Scr_CalcLocalVarsArrayVariableRef(expr.node[1], block);
	}
}

static void EmitWaittillFrameEnd(sval_u sourcePos)
{
	EmitOpcode(OP_waittillFrameEnd, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT | SOURCE_TYPE_WAIT);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void Scr_CalcLocalVarsAssignmentStatement(sval_u lhs, sval_u rhs, scr_block_s *block)
{
	Scr_CalcLocalVarsVariableExpressionRefInternal(lhs, block);
}

static void EmitPrimitiveExpression(sval_u expr, scr_block_s *block)
{
	VariableCompileValue constValue;

	if (EmitOrEvalPrimitiveExpression(expr, &constValue, block))
	{
		EmitValue(&constValue);
	}
}

static void EmitCallBuiltinMethodOpcode(int param_count, sval_u sourcePos)
{
	uint32_t opcode;

	if (param_count <= 5)
		opcode = OP_CallBuiltinMethod0 + param_count;
	else
		opcode = OP_CallBuiltinMethod;

	EmitOpcode(opcode, -param_count, CALL_BUILTIN);


	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT | SOURCE_TYPE_BUILTIN_CALL);

	if (opcode == OP_CallBuiltinMethod)
	{
		EmitByte(param_count);
	}
}

static void EmitCallBuiltinOpcode(int param_count, sval_u sourcePos)
{
	uint32_t opcode;

	if (param_count <= 5)
		opcode = OP_CallBuiltin0 + param_count;
	else
		opcode = OP_CallBuiltin;

	EmitOpcode(opcode, 1 - param_count, CALL_BUILTIN);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT | SOURCE_TYPE_BUILTIN_CALL);

	if (opcode == OP_CallBuiltin)
	{
		EmitByte(param_count);
	}
}

static void EmitPreFunctionCall(sval_u func_name)
{
	if (func_name.node[0].type == ENUM_script_call)
	{
		scrCompileGlob.prevCumulOffset = scrCompileGlob.cumulOffset;
		EmitOpcode(OP_PreScriptCall, 1, CALL_NONE);
		AddOpcodePos(func_name.node[2].sourcePosValue, SOURCE_TYPE_BREAKPOINT);
	}
}

static __forceinline void EmitPostScriptThreadPointer(sval_u expr, int param_count, bool bMethod, sval_u sourcePos, scr_block_s *block)
{
	EmitExpressionInternal(expr, block);

	if (!bMethod)
		EmitOpcode(OP_ScriptThreadCallPointer, -param_count, CALL_THREAD);
	else
		EmitOpcode(OP_ScriptMethodThreadCallPointer, -param_count - 1, CALL_THREAD);

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT | SOURCE_TYPE_CALL_POINTER);

	EmitByte((byte)param_count);
}

static void EmitPostScriptFunctionPointer(sval_u expr, int param_count, bool bMethod, sval_u nameSourcePos, sval_u sourcePos, scr_block_s *block)
{
	EmitExpressionInternal(expr, block);

	if (!bMethod)
		EmitOpcode(OP_ScriptFunctionCallPointer, -param_count - 1, CALL_FUNCTION);
	else
		EmitOpcode(OP_ScriptMethodCallPointer, -param_count - 2, CALL_FUNCTION);

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_CALL_POINTER);
	AddOpcodePos(nameSourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitCastFieldObject(sval_u sourcePos)
{
	EmitOpcode(OP_CastFieldObject, -1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitDecTop()
{
	EmitOpcode(OP_DecTop, -1, CALL_NONE);
}

static void EmitEmptyArray(sval_u sourcePos)
{
	EmitOpcode(OP_EmptyArray, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitClearArray(sval_u sourcePos, sval_u indexSourcePos)
{
	EmitOpcode(OP_ClearArray, -1, CALL_NONE);
	AddOpcodePos(indexSourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitEvalArrayRef(sval_u sourcePos, sval_u indexSourcePos)
{
	EmitOpcode(OP_EvalArrayRef, -1, CALL_NONE);
	AddOpcodePos(indexSourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitEvalArray(sval_u sourcePos, sval_u indexSourcePos)
{
	EmitOpcode(OP_EvalArray, -1, CALL_NONE);
	AddOpcodePos(indexSourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitGameRef(sval_u sourcePos)
{
	EmitOpcode(OP_GetGameRef, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitAnimObject(sval_u sourcePos)
{
	EmitOpcode(OP_GetAnimObject, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitLevelObject(sval_u sourcePos)
{
	EmitOpcode(OP_GetLevelObject, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitSelfObject(sval_u sourcePos)
{
	EmitOpcode(OP_GetSelfObject, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitAnim(sval_u sourcePos)
{
	EmitOpcode(OP_GetAnim, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitGame(sval_u sourcePos)
{
	EmitOpcode(OP_GetGame, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitLevel(sval_u sourcePos)
{
	EmitOpcode(OP_GetLevel, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitSelf(sval_u sourcePos)
{
	EmitOpcode(OP_GetSelf, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitSize(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	EmitPrimitiveExpression(expr, block);
	EmitOpcode(OP_size, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitBoolComplement(sval_u sourcePos)
{
	EmitOpcode(OP_BoolComplement, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitBoolNot(sval_u sourcePos)
{
	EmitOpcode(OP_BoolNot, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitCastBool(sval_u sourcePos)
{
	EmitOpcode(OP_CastBool, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitRemoveLocalVars(scr_block_s *block, scr_block_s *outerBlock)
{
	if (block->abortLevel != SCR_ABORT_NONE)
	{
		return;
	}

	iassert(block->localVarsPublicCount >= outerBlock->localVarsPublicCount);

	int removeCount = block->localVarsCreateCount - outerBlock->localVarsPublicCount;
	iassert(removeCount >= 0);

	if (!removeCount)
	{
		return;
	}

	[[msvc::forceinline_calls]] EmitOpcode(OP_RemoveLocalVariables, 0, CALL_NONE);
	[[msvc::forceinline_calls]] EmitByte(removeCount);
	block->localVarsCreateCount = block->localVarsPublicCount;
}

static void EmitCreateLocalVars(scr_block_s *block, sval_u sourcePos)
{
	iassert(block->localVarsPublicCount >= block->localVarsCreateCount);

	if (block->localVarsCreateCount == block->localVarsPublicCount)
	{
		return;
	}

	for (int i = block->localVarsCreateCount; i < block->localVarsPublicCount; i++)
	{
		EmitOpcode(OP_CreateLocalVariable, 0, CALL_NONE);
		EmitCanonicalStringConst(block->localVars[i]);
	}

	block->localVarsCreateCount = block->localVarsPublicCount;
}

static void EmitSetVariableField(sval_u sourcePos)
{
	EmitOpcode(OP_SetVariableField, -1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitReturn(void)
{
	EmitOpcode(OP_Return, -1, CALL_NONE);
}

static void EmitEnd()
{
	EmitOpcode(OP_End, 0, CALL_NONE);
}

static void InitThread(int type)
{
	scrCompileGlob.currentCaseStatement = 0;
	scrCompileGlob.bCanBreak = 0;
	scrCompileGlob.currentBreakStatement = 0;
	scrCompileGlob.bCanContinue = 0;
	scrCompileGlob.currentContinueStatement = 0;
	scrCompileGlob.breakChildBlocks = 0;
	scrCompileGlob.continueChildBlocks = 0;

	if (!scrCompileGlob.firstThread[type])
	{
		return;
	}

	scrCompileGlob.firstThread[type] = false;
	scrCompilePub.opcodePos = NULL;
	EmitEnd();

	AddOpcodePos(0, SOURCE_TYPE_NONE);
	AddOpcodePos(0xFFFFFFFE, SOURCE_TYPE_NONE);
}

static void EmitEndStatement(sval_u sourcePos, scr_block_s *block)
{
	if (block->abortLevel == SCR_ABORT_NONE)
	{
		block->abortLevel = SCR_ABORT_RETURN;
	}

	EmitEnd();
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitBoolAndExpression(sval_u expr1, sval_u expr2, sval_u expr1sourcePos, sval_u expr2sourcePos, scr_block_s *block)
{
	const char *nextPos, *pos;
	uint32_t offset;

	EmitExpression(expr1, block);

	EmitOpcode(OP_JumpOnFalseExpr, -1, CALL_NONE);
	AddOpcodePos(expr1sourcePos.sourcePosValue, SOURCE_TYPE_NONE);

	EmitShort(0);

	pos = (const char *)scrCompileGlob.codePos;

	nextPos = TempMalloc(0);

	EmitExpression(expr2, block);
	EmitCastBool(expr2sourcePos);

	offset = (TempMalloc(0) - nextPos);

	iassert(offset < 65536);

	*(unsigned short *)pos = offset;
}

static void EmitBoolOrExpression(sval_u expr1, sval_u expr2, sval_u expr1sourcePos, sval_u expr2sourcePos, scr_block_s *block)
{
	const char *nextPos, *pos;
	uint32_t offset;

	EmitExpression(expr1, block);

	EmitOpcode(OP_JumpOnTrueExpr, -1, CALL_NONE);
	AddOpcodePos(expr1sourcePos.stringValue, SOURCE_TYPE_NONE);

	EmitUnsignedShort(0);

	pos = (const char *)scrCompileGlob.codePos;

	nextPos = TempMalloc(0);

	EmitExpression(expr2, block);
	EmitCastBool(expr2sourcePos);

	offset = (TempMalloc(0) - nextPos);

	iassert(offset < 65536);

	*(unsigned short *)pos = offset;
}

static void EmitArrayVariable(sval_u expr, sval_u index, sval_u sourcePos, sval_u indexSourcePos, scr_block_s *block)
{
	EmitExpression(index, block);
	EmitPrimitiveExpression(expr, block);
	EmitEvalArray(sourcePos, indexSourcePos);
}

static void EmitNOP2(bool lastStatement, uint32_t endSourcePos, scr_block_s *block)
{
	int checksum = scrVarPub.checksum;

	if (lastStatement)
	{
		EmitEnd();
		AddOpcodePos(endSourcePos, SOURCE_TYPE_BREAKPOINT);
	}
	else
	{
		EmitRemoveLocalVars(block, block);
	}

	scrVarPub.checksum = checksum + 1;
}

// jb_mp_s: 0x10227930
static void EmitDeveloperStatementList(sval_u val, sval_u sourcePos, scr_block_s *block, sval_u *devStatBlock)
{
	char *savedPos;
	uint32_t savedChecksum;

	if (scrCompilePub.developer_statement != SCR_DEV_NO)
	{
		CompileError(sourcePos.sourcePosValue, "cannot recurse /#");
		return;
	}

	savedChecksum = scrVarPub.checksum;
	Scr_TransferBlock(block, devStatBlock->block);

	if (scrVarPub.developer_script)
	{
		scrCompilePub.developer_statement = SCR_DEV_YES;
		EmitStatementList(val, false, 0, devStatBlock->block);
		EmitRemoveLocalVars(devStatBlock->block, devStatBlock->block);
	}
	else
	{
		savedPos = TempMalloc(0);
		scrCompilePub.developer_statement = SCR_DEV_IGNORE;
		EmitStatementList(val, false, 0, devStatBlock->block);
		TempMemorySetPos(savedPos);
	}

	scrCompilePub.developer_statement = SCR_DEV_NO;
	scrVarPub.checksum = savedChecksum;
}

// jb_mp_s: 0x10227A70
static void EmitContinueStatement(sval_u sourcePos, scr_block_s *block)
{
	ContinueStatementInfo *newContinueStatement;

	if (!scrCompileGlob.bCanContinue || block->abortLevel != SCR_ABORT_NONE)
	{
		CompileError(sourcePos.stringValue, "illegal continue statement");
		return;
	}

	Scr_AddContinueBlock(block);
	EmitRemoveLocalVars(block, block);

	block->abortLevel = SCR_ABORT_CONTINUE;

	[[msvc::forceinline_calls]] EmitOpcode(OP_jump, 0, CALL_NONE);
	AddOpcodePos(sourcePos.stringValue, SOURCE_TYPE_BREAKPOINT);

	EmitCodepos(0);

	if (scrCompilePub.developer_statement == SCR_DEV_IGNORE)
		return;

	newContinueStatement = (ContinueStatementInfo*)Hunk_AllocateTempMemoryHigh(sizeof(ContinueStatementInfo), "EmitContinueStatement");
	newContinueStatement->codePos = (char *)scrCompileGlob.codePos;
	newContinueStatement->nextCodePos = TempMalloc(0);
	newContinueStatement->next = scrCompileGlob.currentContinueStatement;

	scrCompileGlob.currentContinueStatement = newContinueStatement;
}

// jb_mp_s: 0x10227BC0
static void EmitBreakStatement(sval_u sourcePos, scr_block_s *block)
{
	BreakStatementInfo *newBreakStatement;

	if (!scrCompileGlob.bCanBreak || block->abortLevel != SCR_ABORT_NONE)
	{
		CompileError(sourcePos.sourcePosValue, "illegal break statement");
		return;
	}

	iassert(scrCompileGlob.breakBlock);
	Scr_AddBreakBlock(block);
	EmitRemoveLocalVars(block, scrCompileGlob.breakBlock);

	block->abortLevel = SCR_ABORT_BREAK;

	EmitOpcode(OP_jump, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);

	EmitCodepos(0);

	if (scrCompilePub.developer_statement == SCR_DEV_IGNORE)
		return;

	newBreakStatement = (BreakStatementInfo *)Hunk_AllocateTempMemoryHigh(sizeof(BreakStatementInfo), "EmitBreakStatement");
	newBreakStatement->codePos = (char *)scrCompileGlob.codePos;
	newBreakStatement->nextCodePos = TempMalloc(0);
	newBreakStatement->next = scrCompileGlob.currentBreakStatement;

	scrCompileGlob.currentBreakStatement = newBreakStatement;
}

// jb_mp_s: 0x10226710
static void EmitCaseStatement(sval_u expr, sval_u sourcePos)
{
	uint32_t name;

	switch (expr.node[0].type)
	{
	case ENUM_integer:
		if (!IsValidArrayIndex(expr.node[1].intValue))
		{
			CompileError(sourcePos.sourcePosValue, va("case index %d out of range", expr.node[1].intValue));
			return;
		}

		name = GetInternalVariableIndex(expr.node[1].intValue);
		break;

	case ENUM_string:
		name = expr.node[1].stringValue;
		CompileTransferRefToString(name, 1);
		break;

	default:
		CompileError(sourcePos.sourcePosValue, "case expression must be an int or string");
		return;
	}

	EmitCaseStatementInfo(name, sourcePos);
}

static void EmitExpressionFieldObject(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_primitive_expression:
		EmitPrimitiveExpressionFieldObject(expr.node[1], expr.node[2], block);
		break;

	default:
		CompileError(sourcePos.sourcePosValue, "not an object");
		break;
	}
}

static void EmitArrayPrimitiveExpressionRef(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_variable:
		EmitVariableExpressionRef(expr.node[1], block);
		break;
	case ENUM_game:
		EmitGameRef(expr.node[1]);
		break;
	default:
		CompileError(sourcePos.sourcePosValue, "not an lvalue");
		break;
	}
}

// Folds a binary operator on two constants. An error in it is a compile error.
static bool EvalConstBinaryOperator(int op, VariableValue *value1, VariableValue *value2, sval_u sourcePos)
{
	Scr_EvalBinaryOperator(op, value1, value2);

	if (scrVarDev.error_message)
	{
		CompileError(sourcePos.sourcePosValue, "%s", scrVarDev.error_message);
		return false;
	}

	return true;
}

// jb_mp_s: 0x102268D0
static bool EvalBinaryOperatorExpression(sval_u expr1, sval_u expr2, sval_u opcode, sval_u sourcePos, VariableCompileValue *constValue)
{
	VariableCompileValue constValue1;
	VariableCompileValue constValue2;

	if (!EvalExpression(expr1, &constValue1))
	{
		return false;
	}

	if (!EvalExpression(expr2, &constValue2))
	{
		return false;
	}

	AddRefToValue(constValue1.value.type, constValue1.value.u);
	AddRefToValue(constValue2.value.type, constValue2.value.u);

	if (!EvalConstBinaryOperator(opcode.type, &constValue1.value, &constValue2.value, sourcePos))
	{
		return false;
	}

	constValue->value = constValue1.value;
	constValue->sourcePos = sourcePos;

	return true;
}

static void EmitExpressionListFieldObject(sval_u exprlist, sval_u sourcePos, scr_block_s *block)
{
	sval_u *node = GetSingleParameter(exprlist);

	if (node)
	{
		EmitExpressionFieldObject(node[0].node[0], node[0].node[1], block);
		return;
	}

	CompileError(sourcePos.sourcePosValue, "not an object");
}

// jb_mp_s: 0x10226A30
static void Scr_CreateVector(VariableCompileValue *constValue, VariableValue *value)
{
	float vec[3];

	for (int i = 0; i < 3; i++)
	{
		const Vartype_t type = constValue[i].value.type;
		if (type == VAR_FLOAT)
		{
			vec[2 - i] = constValue[i].value.u.floatValue;
		}
		else if (type == VAR_INTEGER)
		{
			vec[2 - i] = (float)constValue[i].value.u.intValue;
		}
		else
		{
			CompileError(constValue[i].sourcePos.sourcePosValue, "type %s is not a float", var_typename[type]);
			return;
		}
	}

	value->type = VAR_VECTOR;
	value->u.vectorValue = Scr_AllocVector(vec);
}

static __forceinline void LinkThreadCalls(uint32_t threadCountId, const VariableValue *pos, bool fromInclude)
{
	const uint32_t countId = FindVariable(threadCountId, 0);

	if (!countId)
	{
		return;
	}

	const VariableValue count = Scr_EvalVariable(threadCountId, countId);

	for (int i = 0; i < count.u.intValue; i++)
	{
		const uint32_t valueId = FindVariable(threadCountId, i + 1);
		const VariableUnion *value = &GetVariableValueAddress(threadCountId, valueId)->u;
		const int type = GetValueType(Scr_GetChildBankBegin(threadCountId), valueId);

		if (pos->type == VAR_DEVELOPER_CODEPOS)
		{
			if (type == VAR_CODEPOS)
			{
				CompileError2((char *)value->codePosValue, "normal script cannot reference a function in a /# ... #/ comment");
				return;
			}
		}
		else if (pos->type == VAR_UNDEFINED)
		{
			CompileError2((char *)value->codePosValue, "unknown function");
			return;
		}

		if (fromInclude && value->codePosValue == (const char *)1)
		{
			CompileError2((char *)1, "unknown function");
			return;
		}

		*(const char **)value->codePosValue = pos->u.codePosValue;
		RemoveVariable(threadCountId, i + 1);
	}

	RemoveVariable(threadCountId, 0);
}

// jb_mp_s: 0x10228630
static void LinkThread(uint32_t fileId, uint32_t fileCountId)
{
	VariableValue emptyValue;

	emptyValue.type = VAR_UNDEFINED;
	emptyValue.u.intValue = 0;

	const uint32_t bankBegin = Scr_GetChildBankBegin(fileCountId);

	for (uint32_t threadPtr = FindFirstSibling(fileCountId); threadPtr; threadPtr = FindNextSibling(bankBegin, threadPtr))
	{
		const uint32_t threadCountId = FindObject(fileCountId, threadPtr);
		const uint32_t posId = FindVariable(fileId, GetVariableName(fileCountId, threadPtr));

		if (posId)
		{
			const VariableValue pos = Scr_EvalVariable(fileId, posId);
			LinkThreadCalls(threadCountId, &pos, false);
		}
		else
		{
			LinkThreadCalls(threadCountId, &emptyValue, false);
		}
	}

	ClearObject(fileCountId);
}

// jb_mp_s: 0x10226D30
static void EmitFunction(sval_u func, sval_u sourcePos)
{
	uint32_t fileCountId, name;
	uintptr_t placeholder;
	VariableValue value, count;

	if (scrCompilePub.developer_statement == SCR_DEV_IGNORE)
	{
		Scr_CompileRemoveRefToString(func.node[1].stringValue);

		if (func.node[0].type == ENUM_far_function)
		{
			Scr_CompileRemoveRefToString(func.node[2].stringValue);
			scrCompilePub.far_function_count--;
		}

		return;
	}

	if (scrCompilePub.developer_statement == SCR_DEV_EVALUATE)
	{
		CompileError(sourcePos.sourcePosValue, "unknown function");
		return;
	}

	if (func.node[0].type != ENUM_local_function)
	{
		iassert(func.node[0].type == ENUM_far_function);

		const uint32_t filename = Scr_CreateCanonicalFilename(SL_ConvertToString(func.node[1].stringValue));
		Scr_CompileRemoveRefToString(func.node[1].stringValue);

		value = Scr_EvalVariable(scrCompilePub.loadedscripts, FindVariable(scrCompilePub.loadedscripts, filename));
		const bool bExists = value.type != VAR_UNDEFINED;

		AddFilePrecache(filename, sourcePos.sourcePosValue, false);

		const uint32_t fileId = GetObject(scrCompilePub.scripts, GetVariable(scrCompilePub.scripts, filename));
		fileCountId = GetObject(scrCompilePub.scriptsCount, GetVariable(scrCompilePub.scriptsCount, filename));

		name = func.node[2].stringValue;
		CompileTransferRefToString(name, 2);
		placeholder = 1;

		if (bExists)
		{
			const uint32_t posId = FindVariable(fileId, name);

			if (!posId)
			{
				CompileError(sourcePos.sourcePosValue, "unknown function");
				return;
			}

			const VariableValue pos = Scr_EvalVariable(fileId, posId);

			if (pos.type == VAR_CODEPOS || scrCompilePub.developer_statement != SCR_DEV_NO)
			{
				EmitCodepos(pos.u.codePosValue);
			}
			else
			{
				CompileError(sourcePos.sourcePosValue, "normal script cannot reference a function in a /# ... #/ comment");
			}

			return;
		}
	}
	else
	{
		fileCountId = scrCompileGlob.threadId;
		name = func.node[1].stringValue;
		CompileTransferRefToString(name, 2);
		placeholder = 0;
	}

	EmitCodepos((const char *)placeholder);

	const uint32_t threadCountId = GetObject(fileCountId, GetVariable(fileCountId, name));
	const uint32_t countId = GetVariable(threadCountId, 0);

	count = Scr_EvalVariable(threadCountId, countId);

	if (count.type == VAR_UNDEFINED)
	{
		count.type = VAR_INTEGER;
		count.u.intValue = 0;
	}

	const uint32_t valueId = GetNewVariable(threadCountId, count.u.intValue + 1);
	value.u.codePosValue = (const char *)scrCompileGlob.codePos;
	value.type = scrCompilePub.developer_statement != SCR_DEV_NO ? VAR_DEVELOPER_CODEPOS : VAR_CODEPOS;
	SetNewVariableValue(threadCountId, valueId, &value);

	count.u.intValue++;
	SetVariableValue(threadCountId, countId, &count);

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

// jb_mp_s: 0x10227040
static void EmitObject(sval_u expr, sval_u sourcePos)
{
	if (scrCompilePub.script_loading)
	{
		CompileError(sourcePos.stringValue, "$ can only be used in the script debugger");
		return;
	}

	signed int ObjectType;
	int classnum;
	const char *s;
	int entnum;
	uint32_t idValue;

	s = SL_ConvertToString(expr.stringValue);
	if (*s == 116)
	{
		idValue = atoi(s + 1);
		if (idValue)
		{
			if (idValue < VARIABLELIST_PARENT_SIZE && !IsObjectFree(idValue))
			{
				ObjectType = GetObjectType(idValue);
				if (ObjectType >= VAR_THREAD && (ObjectType <= VAR_CHILD_THREAD || ObjectType == VAR_DEAD_THREAD))
				{
					EmitOpcode(OP_thread_object, 1, CALL_NONE);
					EmitShort(idValue);
					return;
				}
			}
		}
	LABEL_17:
		CompileError(sourcePos.stringValue, "bad expression");
		return;
	}
	if (*s == 97)
	{
		CompileError(sourcePos.stringValue, "argument expressions not supported in statements");
		return;
	}
	classnum = Scr_GetClassnumForCharId(*s);
	if (classnum < 0)
		goto LABEL_17;
	entnum = atoi(s + 1);
	if (!entnum && s[1] != 48)
		goto LABEL_17;
	EmitOpcode(OP_object, 1, CALL_NONE);
	EmitCodepos((const char *)(uintptr_t)classnum);
	EmitCodepos((const char *)(uintptr_t)entnum);
}

// jb_mp_s: 0x102273C0
static void Scr_PushValue(VariableCompileValue *constValue)
{
	if (scrCompilePub.value_count >= VALUE_STACK_SIZE)
	{
		CompileError(constValue->sourcePos.sourcePosValue, "VALUE_STACK_SIZE exceeded");
		return;
	}

	scrCompileGlob.value_start[scrCompilePub.value_count++] = *constValue;
}

// jb_mp_s: 0x10227690
static int Scr_FindLocalVarIndex(uint32_t name, sval_u sourcePos, bool create, scr_block_s *block)
{
	int i;

	iassert(scrCompilePub.developer_statement != SCR_DEV_EVALUATE);

	if (!block)
	{
		goto unreachable;
	}

	for (i = 0; i < block->localVarsCount; i++)
	{
		if (i == block->localVarsCreateCount)
		{
			block->localVarsCreateCount++;

			EmitOpcode(OP_CreateLocalVariable, 0, CALL_NONE);
			EmitCanonicalStringConst(block->localVars[i]);
		}

		if (block->localVars[i] == name)
		{
			Scr_CompileRemoveRefToString(name);

			if (block->localVarsInitBits[i >> 3] & 1 << (i & 7))
			{
				iassert((block->localVarsCreateCount - 1) >= i);
				return block->localVarsCreateCount - i - 1;
			}

			if (!create || scrCompileGlob.forceNotCreate)
			{
				goto uninitialised;
			}

			block->localVarsInitBits[i >> 3] |= 1 << (i & 7);
			return block->localVarsCreateCount - i - 1;
		}
	}

	if (!create || scrCompileGlob.forceNotCreate)
	{
uninitialised:
		CompileError(sourcePos.sourcePosValue, "uninitialised variable '%s'", SL_ConvertToString(name));
		return 0;
	}

unreachable:
	CompileError(sourcePos.sourcePosValue, "unreachable code");
	return 0;
}

static void EmitAnimTree(sval_u sourcePos)
{
	if (!scrAnimPub.animTreeIndex)
	{
		CompileError(sourcePos.sourcePosValue, "#using_animtree was not specified");
		return;
	}

	EmitGetInteger(scrAnimPub.animTreeIndex, sourcePos);
}

static void CheckFunctionNotDefined(uint32_t parentId, uint32_t id, uint32_t name, uint32_t sourcePos)
{
	const VariableValue pos = Scr_EvalVariable(parentId, id);

	if (pos.type == VAR_UNDEFINED)
	{
		return;
	}

	// SUQOS: DEVIATION - the DLL has no source buffers without "developer" and reads through a null pointer here.
	if (pos.u.codePosValue && scrParserPub.sourceBufferLookup)
	{
		CompileError(sourcePos, "function '%s' already defined in '%s'", SL_ConvertToString(name),
			scrParserPub.sourceBufferLookup[Scr_GetSourceBuffer(pos.u.codePosValue)].buf);
	}
	else
	{
		CompileError(sourcePos, "function '%s' already defined", SL_ConvertToString(name));
	}
}

// jb_mp_s: 0x10226B00
static void SpecifyThreadPosition(uint32_t name, uint32_t sourcePos, int type)
{
	VariableValue pos;

	const uint32_t posId = GetVariable(scrCompileGlob.fileId, name);

	CheckFunctionNotDefined(scrCompileGlob.fileId, posId, name, sourcePos);

	pos.type = (Vartype_t)type;
	pos.u.codePosValue = NULL;
	SetNewVariableValue(scrCompileGlob.fileId, posId, &pos);
}

// jb_mp_s: 0x10227870
static void SpecifyThread(sval_u val)
{
	switch (val.node[0].type)
	{
	case ENUM_begin_developer_thread:
		if (scrCompileGlob.in_developer_thread)
		{
			CompileError(val.node[1].sourcePosValue, "cannot recurse /#");
			return;
		}

		scrCompileGlob.in_developer_thread = true;
		scrCompileGlob.developer_thread_sourcePos = val.node[1].sourcePosValue;
		break;

	case ENUM_end_developer_thread:
		if (!scrCompileGlob.in_developer_thread)
		{
			CompileError(val.node[1].sourcePosValue, "#/ has no matching /#");
			return;
		}

		scrCompileGlob.in_developer_thread = false;
		break;

	case ENUM_thread:
		if (scrCompileGlob.in_developer_thread && !scrVarPub.developer_script)
		{
			return;
		}

		SpecifyThreadPosition(val.node[1].stringValue, val.node[4].sourcePosValue, !scrCompileGlob.in_developer_thread ? VAR_CODEPOS : VAR_DEVELOPER_CODEPOS);

		break;
	}
}

// jb_mp_s: 0x10227F30
static void EmitSwitchStatementList(sval_u val, bool lastStatement, uint32_t endSourcePos, scr_block_s *block)
{
	scr_block_s *oldBreakBlock;
	int *oldBreakChildCount;
	scr_block_s **oldBreakChildBlocks;
	int breakChildCount;
	scr_block_s **breakChildBlocks;
	bool hasDefault;
	sval_u *node, *nextNode;

	oldBreakChildBlocks = scrCompileGlob.breakChildBlocks;
	oldBreakChildCount = scrCompileGlob.breakChildCount;
	oldBreakBlock = scrCompileGlob.breakBlock;

	breakChildCount = 0;

	breakChildBlocks = (scr_block_s **)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s**) * MAX_SWITCH_CASES, "EmitSwitchStatementList");

	scrCompileGlob.breakChildBlocks = breakChildBlocks;
	scrCompileGlob.breakChildCount = &breakChildCount;

	scrCompileGlob.breakBlock = NULL;
	hasDefault = false;

	for (node = val.node[0].node[1].node; node; node = nextNode)
	{
		nextNode = node[1].node;

		if (node[0].node[0].type == ENUM_case || node[0].node[0].type == ENUM_default)
		{
			if (scrCompileGlob.breakBlock)
			{
				iassert(scrCompileGlob.bCanBreak);
				scrCompileGlob.bCanBreak = false;
				EmitRemoveLocalVars(scrCompileGlob.breakBlock, scrCompileGlob.breakBlock);
			}

			if (node[0].node[0].type == ENUM_case)
			{
				scrCompileGlob.breakBlock = node[0].node[3].block;
				EmitCaseStatement(node[0].node[1], node[0].node[2]);
			}

			else
			{
				scrCompileGlob.breakBlock = node[0].node[2].block;
				hasDefault = true;
				EmitDefaultStatement(node[0].node[1]);
			}

			Scr_TransferBlock(block, scrCompileGlob.breakBlock);
			iassert(!scrCompileGlob.bCanBreak);
			scrCompileGlob.bCanBreak = true;
		}
		else
		{
			if (!scrCompileGlob.breakBlock)
			{
				CompileError(endSourcePos, "missing case statement");
				return;
			}

			EmitStatement(node[0], lastStatement && Scr_IsLastStatement(nextNode), endSourcePos, scrCompileGlob.breakBlock);

			if (scrCompileGlob.breakBlock && scrCompileGlob.breakBlock->abortLevel)
			{
				scrCompileGlob.breakBlock = NULL;
				iassert(scrCompileGlob.bCanBreak);
				scrCompileGlob.bCanBreak = false;
			}
		}
	}

	if (scrCompileGlob.breakBlock)
	{
		iassert(scrCompileGlob.bCanBreak);
		scrCompileGlob.bCanBreak = false;
		EmitRemoveLocalVars(scrCompileGlob.breakBlock, scrCompileGlob.breakBlock);
	}

	if (hasDefault)
	{
		if (scrCompileGlob.breakBlock)
		{
			Scr_AddBreakBlock(scrCompileGlob.breakBlock);
		}

		Scr_InitFromChildBlocks(breakChildBlocks, breakChildCount, block);
	}

	scrCompileGlob.breakChildBlocks = oldBreakChildBlocks;
	scrCompileGlob.breakChildCount = oldBreakChildCount;
	scrCompileGlob.breakBlock = oldBreakBlock;
}

// jb_mp_s: 0x10228290
static bool EmitOrEvalBinaryOperatorExpression(sval_u expr1, sval_u expr2, sval_u opcode, sval_u sourcePos, VariableCompileValue *constValue, scr_block_s *block)
{
	VariableCompileValue constValue1, constValue2;

	if (!EmitOrEvalExpression(expr1, &constValue1, block))
	{
		EmitExpression(expr2, block);

		EmitOpcode(opcode.type, -1, CALL_NONE);
		AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);

		return false;
	}

	Scr_PushValue(&constValue1);

	if (EmitOrEvalExpression(expr2, &constValue2, block))
	{
		Scr_PopValue();
		if (!EvalConstBinaryOperator(opcode.type, &constValue1.value, &constValue2.value, sourcePos))
		{
			return false;
		}

		constValue->value = constValue1.value;
		constValue->sourcePos = sourcePos;

		return true;
	}

	EmitOpcode(opcode.type, -1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);

	return false;
}

// jb_mp_s: 0x10228380
static bool EmitOrEvalPrimitiveExpressionList(sval_u exprlist, sval_u sourcePos, VariableCompileValue *constValue, scr_block_s *block)
{
	VariableCompileValue constValue2;
	bool success;
	sval_u *node;

	iassert(constValue);
	int expr_count = GetExpressionCount(exprlist);

	if (expr_count == 1)
	{
		return EmitOrEvalExpression(exprlist.node[0].node[0].node[0], constValue, block);
	}

	if (expr_count != 3)
	{
		CompileError(sourcePos.sourcePosValue, "expression list must have 1 or 3 parameters");
		return 0;
	}

	success = true;

	for (node = exprlist.node[0].node; node; node = node[1].node)
	{
		if (success)
		{
			success = EmitOrEvalExpression(node[0].node[0], &constValue2, block);

			if (success)
			{
				Scr_PushValue(&constValue2);
			}
		}
		else
		{
			EmitExpression(node[0].node[0], block);
		}
	}

	if (success)
	{
		iassert(scrCompilePub.value_count >= 3);
		scrCompilePub.value_count -= 3;
		Scr_CreateVector(&scrCompileGlob.value_start[scrCompilePub.value_count], &constValue->value);
		constValue->sourcePos = sourcePos;
		return true;
	}

	EmitOpcode(OP_vector, -2, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
	AddExpressionListOpcodePos(exprlist);
	return false;
}

static bool EvalPrimitiveExpressionList(sval_u exprlist, sval_u sourcePos, VariableCompileValue *constValue)
{
	VariableCompileValue constValue2[3];
	sval_u *node;
	int i;

	iassert(constValue);
	int expr_count = GetExpressionCount(exprlist);

	if (expr_count == 1)
	{
		return EvalExpression(exprlist.node[0].node[0].node[0], constValue);
	}

	if (expr_count != 3)
	{
		return false;
	}

	for (i = 0, node = exprlist.node[0].node; node; node = node[1].node, i++)
	{
		if (!EvalExpression(node[0].node[0], &constValue2[i]))
		{
			return false;
		}
	}

	Scr_CreateVector(constValue2, &constValue->value);
	constValue->sourcePos = sourcePos;

	return true;
}

static void EmitPostScriptThread(sval_u func, int param_count, bool bMethod, sval_u sourcePos)
{
	if (!bMethod)
		EmitOpcode(OP_ScriptThreadCall, 1 - param_count, CALL_THREAD);
	else
		EmitOpcode(OP_ScriptMethodThreadCall, -param_count, CALL_THREAD);

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT | SOURCE_TYPE_CALL);
	EmitFunction(func, sourcePos);

	EmitByte((byte)param_count);
}

static void EmitPostScriptFunction(sval_u func, int param_count, bool bMethod, sval_u nameSourcePos, scr_block_s *block)
{
	if (!bMethod)
		EmitOpcode(OP_ScriptFunctionCall, -param_count, CALL_FUNCTION);
	else
		EmitOpcode(OP_ScriptMethodCall, -param_count - 1, CALL_FUNCTION);

	AddOpcodePos(nameSourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT | SOURCE_TYPE_CALL);
	EmitFunction(func, nameSourcePos);
}

// jb_mp_s: 0x10228B00
static void EmitGetFunction(sval_u func, sval_u sourcePos)
{
	EmitOpcode(OP_GetFunction, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT | SOURCE_TYPE_GETFUNCTION);
	EmitFunction(func, sourcePos);
}

void EmitAnimation(sval_u anim, sval_u sourcePos)
{
	EmitOpcode(OP_GetAnimation, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
	EmitCodepos((const char *)(intptr_t)-1);

	if (scrCompilePub.developer_statement != SCR_DEV_IGNORE)
		Scr_EmitAnimation((char *)scrCompileGlob.codePos, anim.stringValue, sourcePos.sourcePosValue);

	Scr_CompileRemoveRefToString(anim.stringValue);
}

static void EmitLocalVariableRef(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	const int index = Scr_FindLocalVarIndex(expr.stringValue, sourcePos, 1, block);
	EmitOpcode(index ? OP_EvalLocalVariableRefCached : OP_EvalLocalVariableRefCached0, 0, 0);
	if (index)
		EmitByte(index);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

void EmitLocalVariable(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	const int index = Scr_FindLocalVarIndex(expr.idValue, sourcePos, false, block);
	const uint32_t opcode = index <= 5 ? OP_EvalLocalVariableCached0 + index : OP_EvalLocalVariableCached;
	EmitOpcode(opcode, 1, CALL_NONE);
	if (opcode == OP_EvalLocalVariableCached)
		EmitByte(index);

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
}

static void EmitSafeSetWaittillVariableField(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	byte index = Scr_FindLocalVarIndex(expr.idValue, sourcePos, true, block);

	EmitOpcode(OP_SafeSetWaittillVariableFieldCached, 0, CALL_NONE);
	EmitByte(index);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitSafeSetVariableField(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	int index;

	index = Scr_FindLocalVarIndex(expr.stringValue, sourcePos, 1, block);
	EmitOpcode((index != 0) + OP_SafeSetVariableFieldCached0, 0, 0);
	if (index)
		EmitByte(index);
	AddOpcodePos(sourcePos.stringValue, 0);
}

static void EmitFormalWaittillParameterListRefInternal(sval_u *node, scr_block_s *block)
{
	while (1)
	{
		node = node[1].node;

		if (!node)
		{
			break;
		}

		EmitSafeSetWaittillVariableField(node[0].node[0], node[0].node[1], block);
	}
}

static void EmitFormalParameterListInternal(sval_u *node, scr_block_s *block)
{
	while (1)
	{
		node = node[1].node;

		if (!node)
		{
			break;
		}

		EmitSafeSetVariableField(node[0].node[0], node[0].node[1], block);
	}
}

// jb_mp_s: 0x10228FE0
static bool EvalPrimitiveExpression(sval_u expr, VariableCompileValue *constValue)
{
	switch (expr.node[0].type)
	{
	case ENUM_expression_list:
		return EvalPrimitiveExpressionList(expr.node[1], expr.node[2], constValue);

	case ENUM_integer:
		EvalInteger(expr.node[1].intValue, expr.node[2], constValue);
		return true;

	case ENUM_float:
		EvalFloat(expr.node[1].floatValue, expr.node[2], constValue);
		return true;

	case ENUM_minus_integer:
		EvalInteger(-expr.node[1].intValue, expr.node[2], constValue);
		return true;

	case ENUM_minus_float:
		EvalFloat(-expr.node[1].floatValue, expr.node[2], constValue);
		return true;

	case ENUM_string:
		EvalString(expr.node[1].stringValue, expr.node[2], constValue);
		return true;

	case ENUM_istring:
		EvalIString(expr.node[1].stringValue, expr.node[2], constValue);
		return true;

	case ENUM_undefined:
		EvalUndefined(expr.node[1], constValue);
		return true;

	case ENUM_false:
		EvalInteger(false, expr.node[1], constValue);
		return true;

	case ENUM_true:
		EvalInteger(true, expr.node[1], constValue);
		return true;

	default:
		return false;
	}
}

static void EmitPostScriptThreadCall(sval_u func_name, int param_count, bool bMethod, sval_u sourcePos, sval_u nameSourcePos, scr_block_s *block)
{
	switch (func_name.node[0].type)
	{
	case ENUM_function_pointer:
		EmitPostScriptThreadPointer(func_name.node[1], param_count, bMethod, func_name.node[2], block);
		break;

	case ENUM_function:
		EmitPostScriptThread(func_name.node[1], param_count, bMethod, nameSourcePos);
		break;
	}

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitPostScriptFunctionCall(sval_u func_name, int param_count, bool bMethod, sval_u nameSourcePos, scr_block_s *block)
{
	switch (func_name.node[0].type)
	{
	case ENUM_function_pointer:
		EmitPostScriptFunctionPointer(func_name.node[1], param_count, bMethod, nameSourcePos, func_name.node[2], block);
		break;

	case ENUM_function:
		EmitPostScriptFunction(func_name.node[1], param_count, bMethod, nameSourcePos, block);
		break;
	}
}

static void EmitFormalParameterList(sval_u exprlist, sval_u sourcePos, scr_block_s *block)
{
	EmitFormalParameterListInternal(exprlist.node[0].node, block);

	EmitOpcode(OP_checkclearparams, 0, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static bool EvalExpression(sval_u expr, VariableCompileValue *constValue)
{
	switch (expr.node[0].type)
	{
	case ENUM_primitive_expression:
		return EvalPrimitiveExpression(expr.node[1], constValue);
	case ENUM_binary:
		return EvalBinaryOperatorExpression(expr.node[1], expr.node[2], expr.node[3], expr.node[4], constValue);
	default:
		return false;
	}
}

static void EmitPostFunctionCall(sval_u func_name, int param_count, bool bMethod, scr_block_s *block)
{
	switch (func_name.node[0].type)
	{
	case ENUM_script_call:
		EmitPostScriptFunctionCall(func_name.node[1], param_count, bMethod, func_name.node[2], block);
		break;

	case ENUM_script_thread_call:
		EmitPostScriptThreadCall(func_name.node[1], param_count, bMethod, func_name.node[2], func_name.node[3], block);
		break;
	}
}

// jb_mp_s: 0x10229470
static void Scr_CalcLocalVarsForStatement(sval_u stmt1, sval_u expr, sval_u stmt2, sval_u stmt, scr_block_s *block, sval_u *forStatBlock, sval_u *forStatPostBlock)
{
	scr_block_s **oldContinueChildBlocks, **continueChildBlocks, **breakChildBlocks, **oldBreakChildBlocks;
	int continueChildCount, breakChildCount, abortLevel, i;
	int *oldBreakChildCount, *oldContinueChildCount;
	VariableCompileValue constValue;
	bool constConditional;

	Scr_CalcLocalVarsStatement(stmt1, block);

	if (expr.node[0].type == ENUM_expression)
	{
		constConditional = false;

		if (EvalExpression(expr.node[1], &constValue))
		{
			if (constValue.value.type == VAR_INTEGER || constValue.value.type == VAR_FLOAT)
			{
				Scr_CastBool(&constValue.value);

				if (constValue.value.u.intValue)
				{
					constConditional = true;
				}
			}

			RemoveRefToValue(constValue.value.type, constValue.value.u);
		}
	}
	else
	{
		constConditional = true;
	}

	oldBreakChildBlocks = scrCompileGlob.breakChildBlocks;
	oldBreakChildCount = scrCompileGlob.breakChildCount;

	oldContinueChildBlocks = scrCompileGlob.continueChildBlocks;
	oldContinueChildCount = scrCompileGlob.continueChildCount;

	breakChildCount = 0;
	continueChildCount = 0;

	continueChildBlocks = (scr_block_s **)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s **) * MAX_SWITCH_CASES, "Scr_CalcLocalVarsForStatement");

	scrCompileGlob.continueChildBlocks = continueChildBlocks;
	scrCompileGlob.continueChildCount = &continueChildCount;

	abortLevel = block->abortLevel;

	if (constConditional)
	{

		breakChildBlocks = (scr_block_s **)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s **) * MAX_SWITCH_CASES, "Scr_CalcLocalVarsForStatement");
		scrCompileGlob.breakChildCount = &breakChildCount;
	}
	else
	{
		breakChildBlocks = NULL;
	}

	scrCompileGlob.breakChildBlocks = breakChildBlocks;

	Scr_CopyBlock(block, &forStatBlock->block);
	Scr_CopyBlock(block, &forStatPostBlock->block);

	Scr_CalcLocalVarsStatement(stmt, forStatBlock->block);
	Scr_AddContinueBlock(forStatBlock->block);

	for (i = 0; i < continueChildCount; i++)
	{
		Scr_AppendChildBlocks(&continueChildBlocks[i], 1, block);
	}

	Scr_CalcLocalVarsStatement(stmt2, forStatPostBlock->block);

	Scr_AppendChildBlocks(&forStatPostBlock->block, 1, block);
	Scr_MergeChildBlocks(&forStatPostBlock->block, 1, block);

	if (constConditional)
	{
		Scr_AppendChildBlocks(breakChildBlocks, breakChildCount, block);
	}

	Scr_MergeChildBlocks(&forStatBlock->block, 1, block);

	scrCompileGlob.breakChildBlocks = oldBreakChildBlocks;
	scrCompileGlob.breakChildCount = oldBreakChildCount;

	scrCompileGlob.continueChildBlocks = oldContinueChildBlocks;
	scrCompileGlob.continueChildCount = oldContinueChildCount;
}

// jb_mp_s: 0x10229680
static void Scr_CalcLocalVarsWhileStatement(sval_u expr, sval_u stmt, scr_block_s *block, sval_u *whileStatBlock)
{
	scr_block_s **oldContinueChildBlocks, **continueChildBlocks, **breakChildBlocks, **oldBreakChildBlocks;
	int continueChildCount, breakChildCount, abortLevel, i;
	int *oldBreakChildCount, *oldContinueChildCount;
	VariableCompileValue constValue;
	bool constConditional;

	constConditional = false;

	if (EvalExpression(expr, &constValue))
	{
		if (constValue.value.type == VAR_INTEGER || constValue.value.type == VAR_FLOAT)
		{
			Scr_CastBool(&constValue.value);

			if (constValue.value.u.intValue)
			{
				constConditional = true;
			}
		}

		RemoveRefToValue(constValue.value.type, constValue.value.u);
	}

	oldBreakChildBlocks = scrCompileGlob.breakChildBlocks;
	oldBreakChildCount = scrCompileGlob.breakChildCount;

	oldContinueChildBlocks = scrCompileGlob.continueChildBlocks;
	oldContinueChildCount = scrCompileGlob.continueChildCount;

	breakChildCount = 0;
	continueChildCount = 0;

	continueChildBlocks = (scr_block_s **)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s **) * MAX_SWITCH_CASES, "Scr_CalcLocalVarsWhileStatement");

	scrCompileGlob.continueChildBlocks = continueChildBlocks;
	scrCompileGlob.continueChildCount = &continueChildCount;

	abortLevel = block->abortLevel;

	if (constConditional)
	{

		breakChildBlocks = (scr_block_s **)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s **) * MAX_SWITCH_CASES, "Scr_CalcLocalVarsWhileStatement");
		scrCompileGlob.breakChildCount = &breakChildCount;
	}
	else
	{
		breakChildBlocks = NULL;
	}

	scrCompileGlob.breakChildBlocks = breakChildBlocks;

	Scr_CopyBlock(block, &whileStatBlock->block);

	Scr_CalcLocalVarsStatement(stmt, whileStatBlock->block);
	Scr_AddContinueBlock(whileStatBlock->block);

	for (i = 0; i < continueChildCount; i++)
	{
		Scr_AppendChildBlocks(&continueChildBlocks[i], 1, block);
	}

	if (constConditional)
	{
		Scr_AppendChildBlocks(breakChildBlocks, breakChildCount, block);
	}

	Scr_MergeChildBlocks(&whileStatBlock->block, 1, block);

	scrCompileGlob.breakChildBlocks = oldBreakChildBlocks;
	scrCompileGlob.breakChildCount = oldBreakChildCount;

	scrCompileGlob.continueChildBlocks = oldContinueChildBlocks;
	scrCompileGlob.continueChildCount = oldContinueChildCount;
}

// jb_mp_s: 0x10229820
static void EmitMethod(sval_u expr, sval_u func_name, sval_u params, sval_u methodSourcePos, bool bStatement, scr_block_s *block)
{
	VariableValue value;
	uint32_t methId, name;
	char *savedPos = NULL;
	void (*meth)(scr_entref_t);
	int type, param_count;
	const char *pName;
	sval_u sourcePos;

	name = Scr_GetBuiltin(func_name);

	if (!name)
	{
		goto script_method;
	}

	pName = SL_ConvertToString(name);
	sourcePos = func_name.node[2];

	if (scrCompilePub.developer_statement == SCR_DEV_EVALUATE)
	{
		type = BUILTIN_ANY;
		meth = scr_host.getMethod(&pName, &type);
	}
	else
	{
		methId = FindVariable(scrCompilePub.builtinMeth, name);

		if (methId)
		{
			value = Scr_EvalVariable(scrCompilePub.builtinMeth, methId);
			type = Scr_GetUncacheType(value.type);

			meth = (void (*)(scr_entref_t))value.u.codePosValue;
		}
		else
		{
			type = BUILTIN_ANY;
			meth = scr_host.getMethod(&pName, &type);

			methId = GetNewVariable(scrCompilePub.builtinMeth, name);

			value.u.codePosValue = (const char *)meth;
			value.type = (Vartype_t)Scr_GetCacheType(type);

			SetVariableValue(scrCompilePub.builtinMeth, methId, &value);
		}
	}

	if (!meth)
	{
		goto script_method;
	}

	if (type == BUILTIN_DEVELOPER_ONLY)
	{
		Scr_BeginDevScript(&type, &savedPos);

		if (type == BUILTIN_DEVELOPER_ONLY && !bStatement)
		{
			CompileError(sourcePos.sourcePosValue, "return value of developer command can not be accessed if not in a /# ... #/ comment");
			return;
		}
	}

	param_count = EmitExpressionList(params, block);
	EmitPrimitiveExpression(expr, block);

	if (param_count >= 256)
	{
		CompileError(sourcePos.sourcePosValue, "parameter count exceeds 256");
		return;
	}

	Scr_CompileRemoveRefToString(name);
	EmitCallBuiltinMethodOpcode(param_count, sourcePos);

	EmitShort(AddFunction((uintptr_t)meth, pName));

	AddOpcodePos(methodSourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	AddExpressionListOpcodePos(params);

	if (bStatement)
	{
		EmitDecTop();
	}


	if (type == BUILTIN_DEVELOPER_ONLY)
	{
		Scr_EndDevScript(type, &savedPos);
	}
	return;

script_method:
	if (scrCompilePub.developer_statement == SCR_DEV_EVALUATE)
	{
		CompileError(func_name.node[2].sourcePosValue, "unknown builtin method");
		return;
	}
	EmitPreFunctionCall(func_name);

	param_count = EmitExpressionList(params, block);

	EmitPrimitiveExpression(expr, block);
	EmitPostFunctionCall(func_name, param_count, true, block);

	AddOpcodePos(methodSourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	AddExpressionListOpcodePos(params);

	if (bStatement)
	{
		EmitDecTop();
	}
}

// jb_mp_s: 0x10229AC0
static void EmitCall(sval_u func_name, sval_u params, bool bStatement, scr_block_s *block)
{
	VariableValue value;
	uint32_t funcId, name;
	char *savedPos = NULL;
	void (*func)();
	int type, param_count;
	const char *pName;
	sval_u sourcePos;

	name = Scr_GetBuiltin(func_name);

	if (!name)
	{
		goto script_function;
	}

	pName = SL_ConvertToString(name);
	sourcePos = func_name.node[2];
	funcId = FindVariable(scrCompilePub.builtinFunc, name);

	if (funcId)
	{
		value = Scr_EvalVariable(scrCompilePub.builtinFunc, funcId);
		type = Scr_GetUncacheType(value.type);

		func = (void (*)())value.u.codePosValue;
	}
	else
	{
		type = BUILTIN_ANY;
		func = scr_host.getFunction(&pName, &type);

		funcId = GetNewVariable(scrCompilePub.builtinFunc, name);

		value.u.codePosValue = (const char *)func;
		value.type = (Vartype_t)Scr_GetCacheType(type);

		SetVariableValue(scrCompilePub.builtinFunc, funcId, &value);
	}

	if (!func)
	{
		goto script_function;
	}

	if (type == BUILTIN_DEVELOPER_ONLY)
	{
		Scr_BeginDevScript(&type, &savedPos);

		if (type == BUILTIN_DEVELOPER_ONLY && !bStatement)
		{
			CompileError(sourcePos.sourcePosValue, "return value of developer command can not be accessed if not in a /# ... #/ comment");
			return;
		}
	}

	param_count = EmitExpressionList(params, block);

	if (param_count >= 256)
	{
		CompileError(sourcePos.stringValue, "parameter count exceeds 256");
		return;
	}

	Scr_CompileRemoveRefToString(name);
	EmitCallBuiltinOpcode(param_count, sourcePos);

	EmitShort(AddFunction((uintptr_t)func, pName));

	AddExpressionListOpcodePos(params);

	if (bStatement)
	{
		EmitDecTop();
	}

	if (type == BUILTIN_DEVELOPER_ONLY)
	{
		Scr_EndDevScript(type, &savedPos);
	}
	return;

script_function:
	EmitPreFunctionCall(func_name);
	param_count = EmitExpressionList(params, block);
	EmitPostFunctionCall(func_name, param_count, 0, block);
	AddExpressionListOpcodePos(params);

	if (bStatement)
	{
		EmitDecTop();
	}
}

// jb_mp_s: 0x10229CE0
static void Scr_CalcLocalVarsStatement(sval_u val, scr_block_s *block)
{
	switch (val.node[0].type)
	{
	case ENUM_assignment:
		Scr_CalcLocalVarsAssignmentStatement(val.node[1], val.node[2], block);
		break;

	case ENUM_return:
	case ENUM_return2:
		if (block->abortLevel == SCR_ABORT_NONE)
			block->abortLevel = SCR_ABORT_RETURN;
		break;

	case ENUM_if:
		Scr_CalcLocalVarsIfStatement(val.node[2], block, &val.node[4]);
		break;

	case ENUM_if_else:
		Scr_CalcLocalVarsIfElseStatement(val.node[2], val.node[3], block, &val.node[6], &val.node[7]);
		break;

	case ENUM_while:
		Scr_CalcLocalVarsWhileStatement(val.node[1], val.node[2], block, &val.node[5]);
		break;

	case ENUM_for:
		Scr_CalcLocalVarsForStatement(val.node[1], val.node[2], val.node[3], val.node[4], block, &val.node[7], &val.node[8]);
		break;

	case ENUM_inc:
	case ENUM_dec:
		Scr_CalcLocalVarsIncStatement(val.node[1], block);
		break;

	case ENUM_binary_equals:
		Scr_CalcLocalVarsBinaryEqualsOperatorExpression(val.node[1], block);
		break;

	case ENUM_statement_list:
		Scr_CalcLocalVarsStatementList(val.node[1], block);
		break;

	case ENUM_developer_statement_list:
		Scr_CalcLocalVarsDeveloperStatementList(val.node[1], block, &val.node[3]);
		break;

	case ENUM_waittill:
		Scr_CalcLocalVarsWaittillStatement(val.node[2], block);
		break;

	case ENUM_switch:
		Scr_CalcLocalVarsSwitchStatement(val.node[2], block);
		break;

	case ENUM_break:
		Scr_AddBreakBlock(block);
		if (block->abortLevel == SCR_ABORT_NONE)
			block->abortLevel = SCR_ABORT_BREAK;
		break;

	case ENUM_continue:
		Scr_AddContinueBlock(block);
		if (block->abortLevel == SCR_ABORT_NONE)
			block->abortLevel = SCR_ABORT_CONTINUE;
		break;
	}
}

static void EmitCallExpressionFieldObject(sval_u expr, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_call:
		EmitCall(expr.node[1], expr.node[2], false, block);
		EmitCastFieldObject(expr.node[3]);
		break;

	case ENUM_method:
		EmitMethod(expr.node[1], expr.node[2], expr.node[3], expr.node[4], false, block);
		EmitCastFieldObject(expr.node[5]);
		break;
	}
}

static void EmitCallExpression(sval_u expr, bool bStatement, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_call:
		EmitCall(expr.node[1], expr.node[2], bStatement, block);
		break;
	case ENUM_method:
		EmitMethod(expr.node[1], expr.node[2], expr.node[3], expr.node[4], bStatement, block);
		break;
	}

}

static void Scr_CalcLocalVarsStatementList(sval_u val, scr_block_s *block)
{
	for (sval_u *node = val.node[0].node[1].node; node; node = node[1].node)
	{
		Scr_CalcLocalVarsStatement(node[0], block);
	}
}

static void EmitCallExpressionStatement(sval_u expr, scr_block_s *block)
{
	EmitCallExpression(expr, true, block);
}

static void EmitPrimitiveExpressionFieldObject(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_call_expression:
		EmitCallExpressionFieldObject(expr.node[1], block);
		break;

	case ENUM_variable:
		EmitVariableExpression(expr.node[1], block);
		EmitCastFieldObject(expr.node[2]);
		break;

	case ENUM_self:
		EmitSelfObject(expr.node[1]);
		break;

	case ENUM_level:
		EmitLevelObject(expr.node[1]);
		break;

	case ENUM_anim:
		EmitAnimObject(expr.node[1]);
		break;

	case ENUM_expression_list:
		EmitExpressionListFieldObject(expr.node[1], sourcePos, block);
		break;

	default:
		CompileError(sourcePos.sourcePosValue, "not an object");
		break;
	}
}

static void EmitClearFieldVariable(sval_u expr, sval_u field, sval_u sourcePos, sval_u rhsSourcePos, scr_block_s *block)
{
	EmitPrimitiveExpressionFieldObject(expr, sourcePos, block);
	EmitOpcode(OP_ClearFieldVariable, 0, CALL_NONE);
	AddOpcodePos(rhsSourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	EmitCanonicalString(field.stringValue);
}

static void EmitFieldVariableRef(sval_u expr, sval_u field, sval_u sourcePos, scr_block_s *block)
{
	EmitPrimitiveExpressionFieldObject(expr, sourcePos, block);
	EmitOpcode(OP_EvalFieldVariableRef, 0, CALL_NONE);
	EmitCanonicalString(field.stringValue);
}

static void EmitFieldVariable(sval_u expr, sval_u field, sval_u sourcePos, scr_block_s *block)
{
	EmitPrimitiveExpressionFieldObject(expr, sourcePos, block);
	EmitOpcode(OP_EvalFieldVariable, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	EmitCanonicalString(field.stringValue);
}

static void Scr_CalcLocalVarsThread(sval_u exprlist, sval_u stmtlist, sval_u *stmttblock)
{
	scrCompileGlob.forceNotCreate = false;

	stmttblock->block = (scr_block_s *)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s), "Scr_CalcLocalVarsThread");

	stmttblock->block->abortLevel = SCR_ABORT_NONE;
	stmttblock->block->localVarsCreateCount = 0;
	stmttblock->block->localVarsCount = 0;
	stmttblock->block->localVarsPublicCount = 0;

	memset(stmttblock->block->localVarsInitBits, 0, sizeof(stmttblock->block->localVarsInitBits));

	Scr_CalcLocalVarsFormalParameterList(exprlist, stmttblock->block);
	Scr_CalcLocalVarsStatementList(stmtlist, stmttblock->block);
}

// jb_mp_s: 0x1022A2D0
static void EmitVariableExpression(sval_u expr, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_local_variable:
		EmitLocalVariable(expr.node[1], expr.node[2], block);
		break;

	case ENUM_array_variable:
		EmitArrayVariable(expr.node[1], expr.node[2], expr.node[3], expr.node[4], block);
		break;

	case ENUM_field_variable:
		EmitFieldVariable(expr.node[1], expr.node[2], expr.node[3], block);
		break;

	case ENUM_self_field:
		if (scrCompilePub.script_loading)
			CompileError(expr.node[2].sourcePosValue, "self field can only be used in the script debugger");
		else
			CompileError(expr.node[2].sourcePosValue, "self field in assignment expression not currently supported");
		break;

	case ENUM_object:
		EmitObject(expr.node[1], expr.node[2]);
		break;
	}
}

// jb_mp_s: 0x10223FC0
uint32_t __cdecl Scr_GetBuiltin(sval_u func_name)
{
    if (func_name.node[0].type != ENUM_script_call)
        return 0;

    func_name = func_name.node[1];

    if (func_name.node[0].type != ENUM_function)
        return 0;

    func_name = func_name.node[1];

    if (func_name.node[0].type != ENUM_local_function)
        return 0;

    // A function of this file hides a builtin with the same name.
    if (scrCompilePub.developer_statement != SCR_DEV_EVALUATE
        && FindVariable(scrCompileGlob.fileId, func_name.node[1].idValue))
        return 0;

    return func_name.node[1].idValue;
}

// jb_mp_s: 0x1022A400
static bool EmitOrEvalPrimitiveExpression(sval_u expr, VariableCompileValue *constValue, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_expression_list:
		return EmitOrEvalPrimitiveExpressionList(expr.node[1], expr.node[2], constValue, block);

	case ENUM_call_expression:
		EmitCallExpression(expr.node[1], false, block);
		return false;

	case ENUM_variable:
		EmitVariableExpression(expr.node[1], block);
		return false;

	case ENUM_self:
		EmitSelf(expr.node[1]);
		return false;

	case ENUM_level:
		EmitLevel(expr.node[1]);
		return false;

	case ENUM_game:
		EmitGame(expr.node[1]);
		return false;

	case ENUM_anim:
		EmitAnim(expr.node[1]);
		return false;

	case ENUM_size_field:
		EmitSize(expr.node[1], expr.node[2], block);
		return false;

	case ENUM_function:
		EmitGetFunction(expr.node[1], expr.node[2]);
		return false;

	case ENUM_empty_array:
		EmitEmptyArray(expr.node[1]);
		return false;

	case ENUM_animation:
		EmitAnimation(expr.node[1], expr.node[2]);
		return false;

	case ENUM_animtree:
		EmitAnimTree(expr.node[1]);
		return false;

	case ENUM_breakon:
		EmitBreakOn(expr.node[1], expr.node[2], expr.node[3]);
		return false;

	default:
		return EvalPrimitiveExpression(expr, constValue);
	}
}

// jb_mp_s: 0x1022A5C0
static bool EmitOrEvalExpression(sval_u expr, VariableCompileValue *constValue, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_primitive_expression:
		return EmitOrEvalPrimitiveExpression(expr.node[1], constValue, block);

	case ENUM_bool_or:
		EmitBoolOrExpression(expr.node[1], expr.node[2], expr.node[3], expr.node[4], block);
		return false;

	case ENUM_bool_and:
		EmitBoolAndExpression(expr.node[1], expr.node[2], expr.node[3], expr.node[4], block);
		return false;

	case ENUM_binary:
		return EmitOrEvalBinaryOperatorExpression(expr.node[1], expr.node[2], expr.node[3], expr.node[4], constValue, block);

	case ENUM_bool_not:
		EmitExpression(expr.node[1], block);
		EmitBoolNot(expr.node[2]);
		return false;

	case ENUM_bool_complement:
		EmitExpression(expr.node[1], block);
		EmitBoolComplement(expr.node[2]);
		return false;

	default:
		return false;
	}
}

static void EmitBreakOn(sval_u expr, sval_u param, sval_u sourcePos)
{
	CompileError(sourcePos.sourcePosValue, "illegal function name");
}

// jb_mp_s: 0x1022A730
static void EmitForStatement(sval_u stmt1, sval_u expr, sval_u stmt2, sval_u stmt, sval_u sourcePos, sval_u forSourcePos, scr_block_s *block, sval_u *forStatBlock, sval_u *forStatPostBlock)
{
	const int32_t bOldCanBreak = scrCompileGlob.bCanBreak;
	BreakStatementInfo *oldBreakStatement = scrCompileGlob.currentBreakStatement;
	scrCompileGlob.bCanBreak = false;
	const bool bOldCanContinue = scrCompileGlob.bCanContinue;
	ContinueStatementInfo *oldContinueStatement = scrCompileGlob.currentContinueStatement;
	scrCompileGlob.bCanContinue = false;
	EmitStatement(stmt1, 0, 0, block);
	Scr_TransferBlock(block, forStatBlock->block);
	EmitCreateLocalVars(forStatBlock->block, forSourcePos);
	iassert(forStatBlock->block->localVarsCreateCount <= block->localVarsCount);
	block->localVarsCreateCount = forStatBlock->block->localVarsCreateCount;
	Scr_TransferBlock(block, forStatPostBlock->block);
	const char *pos1 = TempMalloc(0);
	bool constConditional;
	if (expr.node[0].type == ENUM_expression)
	{
		constConditional = false;
		VariableCompileValue constValue;
		if (EmitOrEvalExpression(expr.node[1], &constValue, block))
		{
			if (constValue.value.type == VAR_INTEGER || constValue.value.type == VAR_FLOAT)
			{
				Scr_CastBool(&constValue.value);
				if (!constValue.value.u.intValue)
					CompileError(sourcePos.stringValue, "conditional expression cannot be always false");
				constConditional = true;
			}
			else
			{
				EmitValue(&constValue);
			}
		}
	}
	else
	{
		constConditional = true;
	}
	scr_block_s **oldBreakChildBlocks = scrCompileGlob.breakChildBlocks;
	int *oldBreakChildCount = scrCompileGlob.breakChildCount;
	scr_block_s *oldBreakBlock = scrCompileGlob.breakBlock;
	scr_block_s **oldContinueChildBlocks = scrCompileGlob.continueChildBlocks;
	int *oldContinueChildCount = scrCompileGlob.continueChildCount;
	int breakChildCount = 0;
	int continueChildCount = 0;
	scr_block_s **continueChildBlocks = (scr_block_s **)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s *) * MAX_SWITCH_CASES, "EmitForStatement");
	scrCompileGlob.continueChildBlocks = continueChildBlocks;
	scrCompileGlob.continueChildCount = &continueChildCount;
	scrCompileGlob.breakBlock = forStatBlock->block;
	const char *pos2;
	const char *nextPos2;
	scr_block_s **breakChildBlocks;
	if (!constConditional)
	{
		EmitOpcode(OP_JumpOnFalse, -1, CALL_NONE);
		AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
		EmitShort(0);
		pos2 = (const char *)scrCompileGlob.codePos;
		nextPos2 = TempMalloc(0);
		breakChildBlocks = NULL;
	}
	else
	{
		pos2 = NULL;
		nextPos2 = NULL;
		breakChildBlocks = (scr_block_s **)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s *) * MAX_SWITCH_CASES, "EmitForStatement");
		scrCompileGlob.breakChildCount = &breakChildCount;
	}
	scrCompileGlob.breakChildBlocks = breakChildBlocks;
	scrCompileGlob.bCanBreak = true;
	scrCompileGlob.currentBreakStatement = NULL;
	scrCompileGlob.bCanContinue = true;
	scrCompileGlob.currentContinueStatement = NULL;
	EmitStatement(stmt, 0, 0, forStatBlock->block);
	Scr_AddContinueBlock(forStatBlock->block);
	scrCompileGlob.bCanBreak = false;
	scrCompileGlob.bCanContinue = false;
	ConnectContinueStatements();
	Scr_InitFromChildBlocks(continueChildBlocks, continueChildCount, forStatPostBlock->block);
	EmitStatement(stmt2, 0, 0, forStatPostBlock->block);
	EmitOpcode(OP_jumpback, 0, CALL_NONE);
	AddOpcodePos(forSourcePos.stringValue, SOURCE_TYPE_NONE);

	if (stmt.node[0].type == ENUM_statement_list)
	{
		AddOpcodePos(stmt.node[3].sourcePosValue, SOURCE_TYPE_BREAKPOINT);
	}

	EmitShort(0);
	uint32_t offset = TempMalloc(0) - pos1;
	iassert(offset < 65536);
	*(unsigned short *)scrCompileGlob.codePos = offset;
	if (pos2)
	{
		offset = TempMalloc(0) - nextPos2;
		iassert(offset < 65536);
		*(unsigned short *)pos2 = offset;
	}
	ConnectBreakStatements();
	scrCompileGlob.bCanBreak = bOldCanBreak;
	scrCompileGlob.currentBreakStatement = oldBreakStatement;
	scrCompileGlob.bCanContinue = bOldCanContinue;
	scrCompileGlob.currentContinueStatement = oldContinueStatement;
	if (constConditional)
		Scr_InitFromChildBlocks(breakChildBlocks, breakChildCount, block);
	scrCompileGlob.breakChildBlocks = oldBreakChildBlocks;
	scrCompileGlob.breakChildCount = oldBreakChildCount;
	scrCompileGlob.breakBlock = oldBreakBlock;
	scrCompileGlob.continueChildBlocks = oldContinueChildBlocks;
	scrCompileGlob.continueChildCount = oldContinueChildCount;
}

// jb_mp_s: 0x1022AC10
static void EmitWhileStatement(sval_u expr, sval_u stmt, sval_u sourcePos, sval_u whileSourcePos, scr_block_s *block, sval_u *whileStatBlock)
{
	ContinueStatementInfo *oldContinueStatement;
	int breakChildCount;
	int *oldBreakChildCount;
	scr_block_s **breakChildBlocks;
	BreakStatementInfo *oldBreakStatement;
	bool constConditional;
	uint32_t offset;
	bool bOldCanBreak;
	bool bOldCanContinue;
	int *oldContinueChildCount;
	VariableCompileValue constValue;
	const char *pos1;
	const char *nextPos2;
	scr_block_s **oldBreakChildBlocks;
	const char *pos2;
	scr_block_s **oldContinueChildBlocks;
	scr_block_s *oldBreakBlock;

	bOldCanBreak = scrCompileGlob.bCanBreak;
	oldBreakStatement = scrCompileGlob.currentBreakStatement;
	bOldCanContinue = scrCompileGlob.bCanContinue;
	scrCompileGlob.bCanBreak = false;
	scrCompileGlob.bCanContinue = false;
	oldContinueStatement = scrCompileGlob.currentContinueStatement;
	Scr_TransferBlock(block, whileStatBlock->block);
	EmitCreateLocalVars(whileStatBlock->block, whileSourcePos);
	iassert(whileStatBlock->block->localVarsCreateCount <= block->localVarsCount);
	block->localVarsCreateCount = whileStatBlock->block->localVarsCreateCount;
	pos1 = TempMalloc(0);
	constConditional = 0;
	if (EmitOrEvalExpression(expr, &constValue, block))
	{
		if (constValue.value.type == VAR_INTEGER || constValue.value.type == VAR_FLOAT)
		{
			Scr_CastBool(&constValue.value);
			if (!constValue.value.u.intValue)
				CompileError(sourcePos.stringValue, "conditional expression cannot be always false");
			constConditional = 1;
		}
		else
		{
			EmitValue(&constValue);
		}
	}
	oldBreakChildBlocks = scrCompileGlob.breakChildBlocks;
	oldBreakChildCount = scrCompileGlob.breakChildCount;
	oldBreakBlock = scrCompileGlob.breakBlock;
	oldContinueChildBlocks = scrCompileGlob.continueChildBlocks;
	oldContinueChildCount = scrCompileGlob.continueChildCount;
	breakChildCount = 0;
	scrCompileGlob.continueChildBlocks = 0;
	scrCompileGlob.breakBlock = whileStatBlock->block;
	if (!constConditional)
	{
		EmitOpcode(OP_JumpOnFalse, -1, CALL_NONE);
		AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
		EmitShort(0);
		pos2 = (const char *)scrCompileGlob.codePos;
		nextPos2 = TempMalloc(0);
		breakChildBlocks = NULL;
	}
	else
	{
		pos2 = NULL;
		nextPos2 = NULL;
		breakChildBlocks = (scr_block_s**)Hunk_AllocateTempMemoryHigh(sizeof(scr_block_s *) * MAX_SWITCH_CASES, "EmitWhileStatement");
		scrCompileGlob.breakChildCount = &breakChildCount;
	}
	scrCompileGlob.breakChildBlocks = breakChildBlocks;
	scrCompileGlob.bCanBreak = 1;
	scrCompileGlob.currentBreakStatement = 0;
	scrCompileGlob.bCanContinue = 1;
	scrCompileGlob.currentContinueStatement = 0;
	EmitStatement(stmt, 0, 0, whileStatBlock->block);

	if (whileStatBlock->block->abortLevel != SCR_ABORT_RETURN)
	{
		whileStatBlock->block->abortLevel = SCR_ABORT_NONE;
	}

	scrCompileGlob.bCanBreak = 0;
	scrCompileGlob.bCanContinue = 0;
	ConnectContinueStatements();
	EmitOpcode(OP_jumpback, 0, CALL_NONE);
	AddOpcodePos(whileSourcePos.sourcePosValue, SOURCE_TYPE_NONE);

	if (stmt.node[0].type == ENUM_statement_list)
	{
		AddOpcodePos(stmt.node[3].sourcePosValue, SOURCE_TYPE_BREAKPOINT);
	}

	EmitShort(0);
	offset = TempMalloc(0) - pos1;
	if (offset >= 0x10000)
		MyAssertHandler(".\\script\\scr_compiler.cpp", 3429, 0, "%s", "offset < 65536");
	*(unsigned short*)scrCompileGlob.codePos = offset;
	if (pos2)
	{
		offset = TempMalloc(0) - nextPos2;
		if (offset >= 0x10000)
			MyAssertHandler(".\\script\\scr_compiler.cpp", 3434, 0, "%s", "offset < 65536");
		*(unsigned short *)pos2 = offset;
	}
	ConnectBreakStatements();
	scrCompileGlob.bCanBreak = bOldCanBreak;
	scrCompileGlob.currentBreakStatement = oldBreakStatement;
	scrCompileGlob.bCanContinue = bOldCanContinue;
	scrCompileGlob.currentContinueStatement = oldContinueStatement;
	if (constConditional)
		Scr_InitFromChildBlocks(breakChildBlocks, breakChildCount, block);
	scrCompileGlob.breakChildBlocks = oldBreakChildBlocks;
	scrCompileGlob.breakChildCount = oldBreakChildCount;
	scrCompileGlob.breakBlock = oldBreakBlock;
	scrCompileGlob.continueChildBlocks = oldContinueChildBlocks;
	scrCompileGlob.continueChildCount = oldContinueChildCount;
}

static __forceinline void EmitExpressionInternal(sval_u expr, scr_block_s *block)
{
	VariableCompileValue constValue;

	if (EmitOrEvalExpression(expr, &constValue, block))
	{
		EmitValue(&constValue);
	}
}

static void EmitExpression(sval_u expr, scr_block_s *block)
{
	EmitExpressionInternal(expr, block);
}

static void EmitClearArrayVariable(sval_u expr, sval_u index, sval_u sourcePos, sval_u indexSourcePos, scr_block_s *block)
{
	EmitExpression(index, block);
	EmitArrayPrimitiveExpressionRef(expr, sourcePos, block);
	EmitClearArray(sourcePos, indexSourcePos);
}

static void EmitArrayVariableRef(sval_u expr, sval_u index, sval_u sourcePos, sval_u indexSourcePos, scr_block_s *block)
{
	EmitExpression(index, block);
	EmitArrayPrimitiveExpressionRef(expr, sourcePos, block);
	EmitEvalArrayRef(sourcePos, indexSourcePos);
}

// jb_mp_s: 0x1022B190
static void EmitSwitchStatement(sval_u expr, sval_u stmtlist, sval_u sourcePos, bool lastStatement, uint32_t endSourcePos, scr_block_s *block)
{
	CaseStatementInfo *oldCaseStatement;
	char *pos3;
	BreakStatementInfo *oldBreakStatement;
	bool bOldCanBreak;
	char *nextPos1;
	CaseStatementInfo *caseStatement;
	uint8_t *pos1;
	signed int num;
	uint8_t *pos2;

	oldCaseStatement = scrCompileGlob.currentCaseStatement;
	bOldCanBreak = scrCompileGlob.bCanBreak;
	oldBreakStatement = scrCompileGlob.currentBreakStatement;
	scrCompileGlob.bCanBreak = 0;

	EmitExpression(expr, block);
	EmitOpcode(OP_switch, -1, CALL_NONE);
	EmitCodepos(0);

	pos1 = scrCompileGlob.codePos;
	nextPos1 = TempMalloc(0);
	scrCompileGlob.currentCaseStatement = 0;
	scrCompileGlob.currentBreakStatement = 0;
	EmitSwitchStatementList(stmtlist, lastStatement, endSourcePos, block);

	EmitOpcode(OP_endswitch, 0, CALL_NONE);
	AddOpcodePos(sourcePos.stringValue, SOURCE_TYPE_NONE);
	EmitShort(0);
	pos2 = scrCompileGlob.codePos;
	*(int *)pos1 = scrCompileGlob.codePos - (byte *)nextPos1;
	pos3 = TempMallocAlignStrict(0);
	num = 0;

	caseStatement = scrCompileGlob.currentCaseStatement;

	while (caseStatement)
	{

		EmitCodepos((const char *)(uintptr_t)caseStatement->name);
		EmitCodepos(caseStatement->codePos);
		caseStatement = caseStatement->next;
		num++;
	}

	*(unsigned short *)pos2 = num;

	qsort(pos3, num, 2 * sizeof(const char *), CompareCaseInfo);

	while (num)
	{
		if (num > 1 && *(intptr_t *)pos3 == *((intptr_t *)pos3 + 2))
		{
			for (CaseStatementInfo *caseStatementa = scrCompileGlob.currentCaseStatement; caseStatementa; caseStatementa = caseStatementa->next)
			{

				if ((int)caseStatementa->name == *(intptr_t *)pos3)
				{
					CompileError(caseStatementa->sourcePos, "duplicate case expression");
					return;
				}
			}
		}
		--num;
		pos3 += 2 * sizeof(const char *);
	}

	ConnectBreakStatements();
	scrCompileGlob.currentCaseStatement = oldCaseStatement;
	scrCompileGlob.bCanBreak = bOldCanBreak;
	scrCompileGlob.currentBreakStatement = oldBreakStatement;
}

static void EmitEndOnStatement(sval_u obj, sval_u expr, sval_u sourcePos, sval_u exprSourcePos, scr_block_s *block)
{
	EmitExpression(expr, block);
	EmitPrimitiveExpression(obj, block);
	EmitOpcode(OP_endon, -2, CALL_NONE);
	AddOpcodePos(exprSourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitNotifyStatement(sval_u obj, sval_u exprlist, sval_u sourcePos, sval_u notifySourcePos, scr_block_s *block)
{
	sval_u *node, *start_node;
	int expr_count;

	EmitOpcode(OP_voidCodepos, 1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);

	expr_count = 0;
	start_node = NULL;

	for (node = exprlist.node[0].node; node; node = node[1].node)
	{
		start_node = node;
		EmitExpression(node[0].node[0], block);
		expr_count++;
	}

	iassert(start_node);

	EmitPrimitiveExpression(obj, block);
	EmitOpcode(OP_notify, -expr_count - 2, CALL_NONE);

	AddOpcodePos(notifySourcePos.sourcePosValue, SOURCE_TYPE_NOTIFY);
	AddOpcodePos(start_node[0].node[1].sourcePosValue, SOURCE_TYPE_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

// jb_mp_s: 0x1022B810
static void EmitWaittillmatchStatement(sval_u obj, sval_u exprlist, sval_u sourcePos, sval_u waitSourcePos, scr_block_s *block)
{
	sval_u *node;
	int exprCount;

	node = exprlist.node[0].node[1].node;
	iassert(node);

	for (exprCount = 0; ; exprCount++)
	{
		node = node[1].node;

		if (!node)
		{
			break;
		}

		EmitExpression(node[0].node[0], block);
	}

	node = exprlist.node[0].node[1].node;
	iassert(node);

	EmitExpression(node[0].node[0], block);
	EmitPrimitiveExpression(obj, block);

	EmitOpcode(OP_waittillmatch, -2 - exprCount, CALL_NONE);

	AddOpcodePos(waitSourcePos.sourcePosValue, SOURCE_TYPE_WAIT);
	AddOpcodePos(waitSourcePos.sourcePosValue, SOURCE_TYPE_NONE);

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	AddOpcodePos(node[0].node[1].sourcePosValue, SOURCE_TYPE_NONE);

	while (1)
	{
		node = node[1].node;

		if (!node)
		{
			break;
		}

		AddOpcodePos(node[0].node[1].sourcePosValue, SOURCE_TYPE_NONE);
	}

	iassert(exprCount < 256);

	EmitByte(exprCount);
	EmitOpcode(OP_clearparams, 0, CALL_NONE);
}

// jb_mp_s: 0x1022BA60
static void EmitWaittillStatement(sval_u obj, sval_u exprlist, sval_u sourcePos, sval_u waitSourcePos, scr_block_s *block)
{
	sval_u *node = exprlist.node[0].node[1].node;
	iassert(node);

	EmitExpression(node[0].node[0], block);
	EmitPrimitiveExpression(obj, block);
	EmitOpcode(OP_waittill, -2, CALL_NONE);

	AddOpcodePos(waitSourcePos.sourcePosValue, SOURCE_TYPE_WAIT);
	AddOpcodePos(waitSourcePos.sourcePosValue, SOURCE_TYPE_NONE);

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	AddOpcodePos(node[0].node[1].sourcePosValue, SOURCE_TYPE_NONE);

	EmitFormalWaittillParameterListRefInternal(node, block);
	EmitOpcode(OP_clearparams, 0, CALL_NONE);
}

// jb_mp_s: 0x1022BC50
static void EmitIfElseStatement(sval_u expr, sval_u stmt1, sval_u stmt2, sval_u sourcePos, sval_u elseSourcePos, bool lastStatement, uint32_t endSourcePos, scr_block_s *block, sval_u *ifStatBlock, sval_u *elseStatBlock)
{
	int childCount, checksum;
	scr_block_s *childBlocks[2];
	const char *pos1, *pos2, *nextPos1, *nextPos2;
	uint32_t offset;

	EmitExpression(expr, block);
	childCount = 0;
	pos2 = NULL;
	nextPos2 = NULL;
	EmitOpcode(OP_JumpOnFalse, -1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	EmitUnsignedShort(0);

	pos1 = (const char *)scrCompileGlob.codePos;
	nextPos1 = TempMalloc(0);

	Scr_TransferBlock(block, ifStatBlock->block);

	EmitStatement(stmt1, lastStatement, endSourcePos, ifStatBlock->block);
	EmitRemoveLocalVars(ifStatBlock->block, ifStatBlock->block);

	if (ifStatBlock->block->abortLevel == SCR_ABORT_NONE)
	{
		childBlocks[0] = ifStatBlock->block;
		childCount = 1;
	}

	checksum = scrVarPub.checksum;

	if (lastStatement)
	{
		EmitEnd();
		EmitCodepos(0);
		AddOpcodePos(endSourcePos, SOURCE_TYPE_BREAKPOINT);
	}
	else
	{
		EmitOpcode(OP_jump, 0, CALL_NONE);
		AddOpcodePos(elseSourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
		EmitCodepos(0);

		pos2 = (const char *)scrCompileGlob.codePos;
		nextPos2 = TempMalloc(0);
	}

	scrVarPub.checksum = checksum + 1;

	offset = TempMalloc(0) - nextPos1;
	iassert(offset < 65536);
	*(unsigned short *)pos1 = offset;

	Scr_TransferBlock(block, elseStatBlock->block);

	EmitStatement(stmt2, lastStatement, endSourcePos, elseStatBlock->block);
	EmitNOP2(lastStatement, endSourcePos, elseStatBlock->block);

	if (elseStatBlock->block->abortLevel == SCR_ABORT_NONE)
	{
		childBlocks[childCount] = elseStatBlock->block;
		childCount++;
	}

	if (!lastStatement)
	{
		offset = TempMalloc(0) - nextPos2;
		*(int *)pos2 = offset;
	}

	Scr_InitFromChildBlocks(childBlocks, childCount, block);
}

static void EmitIfStatement(sval_u expr, sval_u stmt, sval_u sourcePos, bool lastStatement, uint32_t endSourcePos, scr_block_s *block, sval_u *ifStatBlock)
{
	const char *pos, *nextPos;
	uint32_t offset;

	EmitExpression(expr, block);
	EmitOpcode(OP_JumpOnFalse, -1, CALL_NONE);
	AddOpcodePos(sourcePos.stringValue, SOURCE_TYPE_NONE);

	EmitShort(0);

	pos = (const char *)scrCompileGlob.codePos;

	nextPos = TempMalloc(0);

	Scr_TransferBlock(block, ifStatBlock->block);

	EmitStatement(stmt, lastStatement, endSourcePos, ifStatBlock->block);
	EmitNOP2(lastStatement, endSourcePos, ifStatBlock->block);

	offset = (TempMalloc(0) - nextPos);
	iassert(offset < 65536);
	*(unsigned short *)pos = offset;
}

static void EmitWaitStatement(sval_u expr, sval_u sourcePos, sval_u waitSourcePos, scr_block_s *block)
{
	EmitExpression(expr, block);
	EmitOpcode(OP_wait, -1, CALL_NONE);

	AddOpcodePos(waitSourcePos.sourcePosValue, SOURCE_TYPE_WAIT);
	AddOpcodePos(waitSourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static void EmitReturnStatement(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	if (block->abortLevel == SCR_ABORT_NONE)
	{
		block->abortLevel = SCR_ABORT_RETURN;
	}

	EmitExpression(expr, block);
	EmitReturn();

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
}

static bool EmitClearVariableExpression(sval_u expr, sval_u rhsSourcePos, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_local_variable:
		return false;

	case ENUM_array_variable:
		EmitClearArrayVariable(expr.node[1], expr.node[2], expr.node[3], expr.node[4], block);
		break;

	case ENUM_field_variable:
		EmitClearFieldVariable(expr.node[1], expr.node[2], expr.node[3], rhsSourcePos, block);
		break;

	case ENUM_self_field:
	case ENUM_object:
		CompileError(expr.node[2].sourcePosValue,
			!scrCompilePub.script_loading ? "not an lvalue" : "$ and self field can only be used in the script debugger");
		break;
	}

	return true;
}

static void EmitVariableExpressionRef(sval_u expr, scr_block_s *block)
{
	switch (expr.node[0].type)
	{
	case ENUM_local_variable:
		EmitLocalVariableRef(expr.node[1], expr.node[2], block);
		break;

	case ENUM_array_variable:
		EmitArrayVariableRef(expr.node[1], expr.node[2], expr.node[3], expr.node[4], block);
		break;

	case ENUM_field_variable:
		EmitFieldVariableRef(expr.node[1], expr.node[2], expr.node[3], block);
		break;

	case ENUM_self_field:
	case ENUM_object:
		CompileError(expr.node[2].sourcePosValue,
			!scrCompilePub.script_loading ? "not an lvalue" : "$ and self field can only be used in the script debugger");
		break;
	}
}

static void EmitBinaryEqualsOperatorExpression(sval_u lhs, sval_u rhs, sval_u opcode, sval_u sourcePos, scr_block_s *block)
{
	iassert(!scrCompileGlob.bConstRefCount);
	scrCompileGlob.bConstRefCount = true;
	EmitVariableExpression(lhs, block);

	iassert(scrCompileGlob.bConstRefCount);
	scrCompileGlob.bConstRefCount = false;
	EmitExpression(rhs, block);

	EmitOpcode((char)opcode.type, -1, CALL_NONE);
	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);

	EmitVariableExpressionRef(lhs, block);
	EmitSetVariableField(sourcePos);
}

static void EmitDecStatement(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	iassert(!scrCompileGlob.forceNotCreate);
	scrCompileGlob.forceNotCreate = true;
	EmitVariableExpressionRef(expr, block);

	iassert(scrCompileGlob.forceNotCreate);
	scrCompileGlob.forceNotCreate = false;
	EmitOpcode(OP_dec, 1, CALL_NONE);

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	EmitSetVariableField(sourcePos);
}

static void EmitIncStatement(sval_u expr, sval_u sourcePos, scr_block_s *block)
{
	iassert(!scrCompileGlob.forceNotCreate);
	scrCompileGlob.forceNotCreate = true;
	EmitVariableExpressionRef(expr, block);

	iassert(scrCompileGlob.forceNotCreate);
	scrCompileGlob.forceNotCreate = false;
	EmitOpcode(OP_inc, 1, CALL_NONE);

	AddOpcodePos(sourcePos.sourcePosValue, SOURCE_TYPE_NONE);
	EmitSetVariableField(sourcePos);
}

// jb_mp_s: 0x1022C710
static void EmitAssignmentStatement(sval_u lhs, sval_u rhs, sval_u sourcePos, sval_u rhsSourcePos, scr_block_s *block)
{
	if (IsUndefinedExpression(rhs))
	{
		if (EmitClearVariableExpression(lhs, rhsSourcePos, block))
		{
			return;
		}
	}

	EmitExpression(rhs, block);
	EmitVariableExpressionRef(lhs, block);
	EmitSetVariableField(sourcePos);
}

// jb_mp_s: 0x1022C7A0
static void EmitStatement(sval_u val, bool lastStatement, uint32_t endSourcePos, scr_block_s *block)
{
	switch (val.node[0].type)
	{
	case ENUM_assignment:
		EmitAssignmentStatement(val.node[1], val.node[2], val.node[3], val.node[4], block);
		break;

	case ENUM_call_expression_statement:
		EmitCallExpressionStatement(val.node[1], block);
		break;

	case ENUM_return:
		EmitReturnStatement(val.node[1], val.node[2], block);
		break;

	case ENUM_return2:
		EmitEndStatement(val.node[1], block);
		break;

	case ENUM_wait:
		EmitWaitStatement(val.node[1], val.node[2], val.node[3], block);
		break;

	case ENUM_if:
		EmitIfStatement(val.node[1], val.node[2], val.node[3], lastStatement, endSourcePos, block, &val.node[4]);
		break;

	case ENUM_if_else:
		EmitIfElseStatement(val.node[1], val.node[2], val.node[3], val.node[4], val.node[5], lastStatement, endSourcePos, block, &val.node[6], &val.node[7]);
		break;

	case ENUM_while:
		EmitWhileStatement(val.node[1], val.node[2], val.node[3], val.node[4], block, &val.node[5]);
		break;

	case ENUM_for:
		EmitForStatement(val.node[1], val.node[2], val.node[3], val.node[4], val.node[5], val.node[6], block, &val.node[7], &val.node[8]);
		break;

	case ENUM_inc:
		EmitIncStatement(val.node[1], val.node[2], block);
		break;

	case ENUM_dec:
		EmitDecStatement(val.node[1], val.node[2], block);
		break;

	case ENUM_binary_equals:
		EmitBinaryEqualsOperatorExpression(val.node[1], val.node[2], val.node[3], val.node[4], block);
		break;

	case ENUM_statement_list:
		EmitStatementList(val.node[1], lastStatement, endSourcePos, block);
		break;

	case ENUM_developer_statement_list:
		EmitDeveloperStatementList(val.node[1], val.node[2], block, &val.node[3]);
		break;

	case ENUM_waittill:
		EmitWaittillStatement(val.node[1], val.node[2], val.node[3], val.node[4], block);
		break;

	case ENUM_waittillmatch:
		EmitWaittillmatchStatement(val.node[1], val.node[2], val.node[3], val.node[4], block);
		break;

	case ENUM_waittillFrameEnd:
		EmitWaittillFrameEnd(val.node[1]);
		break;

	case ENUM_notify:
		EmitNotifyStatement(val.node[1], val.node[2], val.node[3], val.node[4], block);
		break;

	case ENUM_endon:
		EmitEndOnStatement(val.node[1], val.node[2], val.node[3], val.node[4], block);
		break;

	case ENUM_switch:
		EmitSwitchStatement(val.node[1], val.node[2], val.node[3], lastStatement, endSourcePos, block);
		break;

	case ENUM_case:
		CompileError(val.node[2].sourcePosValue, "illegal case statement");
		break;

	case ENUM_default:
		CompileError(val.node[1].sourcePosValue, "illegal default statement");
		break;

	case ENUM_break:
		EmitBreakStatement(val.node[1], block);
		break;

	case ENUM_continue:
		EmitContinueStatement(val.node[1], block);
		break;

	case ENUM_prof_begin:
	case ENUM_prof_end:
		Scr_CompileRemoveRefToString(val.node[1].stringValue);
		break;

	default:
		return;
	}
}

static __forceinline void EmitStatementList_Inline(sval_u val, bool lastStatement, uint32_t endSourcePos, scr_block_s *block)
{
	sval_u *node, *next_node;

	for (next_node = val.node[0].node[1].node; next_node; next_node = node)
	{
		node = next_node[1].node;
		EmitStatement(next_node[0], lastStatement && Scr_IsLastStatement(node), endSourcePos, block);
	}
}

static __declspec(noinline) void EmitStatementList(sval_u val, bool lastStatement, uint32_t endSourcePos, scr_block_s *block)
{
	EmitStatementList_Inline(val, lastStatement, endSourcePos, block);
}

// jb_mp_s: 0x1022CC00
static void EmitThreadInternal(sval_u val, sval_u sourcePos, sval_u endSourcePos, scr_block_s *block)
{
	AddThreadStartOpcodePos(sourcePos.sourcePosValue);

	scrCompileGlob.cumulOffset = 0;
	scrCompileGlob.maxOffset = 0;
	scrCompileGlob.maxCallOffset = 0;

	CompileTransferRefToString(val.node[1].stringValue, 2);

	EmitFormalParameterList(val.node[2], sourcePos, block);
	EmitStatementList_Inline(val.node[3], true, endSourcePos.sourcePosValue, block);

	EmitEnd();

	AddOpcodePos(endSourcePos.sourcePosValue, SOURCE_TYPE_BREAKPOINT);
	AddOpcodePos(0xFFFFFFFE, SOURCE_TYPE_NONE);

	iassert(!scrCompileGlob.cumulOffset);

	if (scrCompileGlob.maxOffset + MAX_VM_STACK_DEPTH * scrCompileGlob.maxCallOffset >= MAX_VM_OPERAND_STACK)
	{
		CompileError(sourcePos.sourcePosValue, "function exceeds operand stack size");
	}
}

static void EmitDeveloperThread(sval_u val, sval_u *stmttblock)
{
	uint32_t savedChecksum;
	char *begin_pos;

	iassert(scrCompilePub.developer_statement == SCR_DEV_NO);

	if (scrVarPub.developer_script)
	{
		scrCompilePub.developer_statement = SCR_DEV_YES;
		InitThread(1);

		const uint32_t posId = FindVariable(scrCompileGlob.fileId, val.node[1].stringValue);
	GetVariableValueAddress(scrCompileGlob.fileId, posId)->u.codePosValue = TempMalloc(0);
		EmitThreadInternal(val, val.node[4], val.node[5], stmttblock->block);
	}
	else
	{
		begin_pos = TempMalloc(0);
		savedChecksum = scrVarPub.checksum;

		scrCompilePub.developer_statement = SCR_DEV_IGNORE;
		InitThread(1);

		EmitThreadInternal(val, val.node[4], val.node[5], stmttblock->block);

		TempMemorySetPos(begin_pos);
		scrVarPub.checksum = savedChecksum;
	}

	scrCompilePub.developer_statement = SCR_DEV_NO;
}

static void EmitNormalThread(sval_u val, sval_u *stmttblock)
{

	InitThread(0);

	const uint32_t posId = FindVariable(scrCompileGlob.fileId, val.node[1].stringValue);
	GetVariableValueAddress(scrCompileGlob.fileId, posId)->u.codePosValue = TempMalloc(0);
	EmitThreadInternal(val, val.node[4], val.node[5], stmttblock->block);
}

// jb_mp_s: 0x1022CE30
static void EmitThread(sval_u val)
{
	switch (val.node[0].type)
	{
	case ENUM_usingtree:
		if (scrCompileGlob.in_developer_thread)
			CompileError(val.node[2].sourcePosValue, "cannot put #using_animtree inside /# ... #/ comment");
		else
		{
			Scr_UsingTree(SL_ConvertToString(val.node[1].stringValue), val.node[3].sourcePosValue);
			Scr_CompileRemoveRefToString(val.node[1].stringValue);
		}
		break;

	case ENUM_end_developer_thread:
		iassert(scrCompileGlob.in_developer_thread);
		scrCompileGlob.in_developer_thread = false;
		break;

	case ENUM_begin_developer_thread:
		iassert(!scrCompileGlob.in_developer_thread);
		scrCompileGlob.in_developer_thread = true;
		break;

	case ENUM_thread:
		Scr_CalcLocalVarsThread(val.node[2], val.node[3], &val.node[6]);
		if (!scrCompileGlob.in_developer_thread)
			EmitNormalThread(val, &val.node[6]);
		else
			EmitDeveloperThread(val, &val.node[6]);
		break;
	}
}

// jb_mp_s: 0x1022CEF0
static void EmitThreadList(sval_u val)
{
	sval_u *node;

	scrCompileGlob.in_developer_thread = false;

	for (node = val.node[0].node[1].node; node; node = node[1].node)
	{
		SpecifyThread(node[0]);
	}

	if (scrCompileGlob.in_developer_thread)
	{
		CompileError(scrCompileGlob.developer_thread_sourcePos, "/# has no matching #/");
	}

	scrCompileGlob.firstThread[0] = true;
	scrCompileGlob.firstThread[1] = true;

	iassert(!scrCompileGlob.in_developer_thread);

	for (node = val.node[0].node[1].node; node; node = node[1].node)
	{
		EmitThread(node[0]);
	}

	iassert(!scrCompileGlob.in_developer_thread);
}

// jb_mp_s: 0x1022CF70
void __cdecl ScriptCompile(
	sval_u val,
	uint32_t fileId,
	uint32_t fileCountId,
	uint32_t scriptId,
	PrecacheEntry *entries,
	int entriesCount)
{
	PrecacheEntry *precachescriptList;
	VariableValue value, loaded;

	scrCompileGlob.fileId = fileId;
	scrCompileGlob.threadId = fileCountId;
	scrCompileGlob.bConstRefCount = 0;

	scrAnimPub.animTreeIndex = 0;

	scrCompilePub.developer_statement = 0;

	if (scrCompilePub.far_function_count)
		precachescriptList = &entries[entriesCount];
	else
		precachescriptList = 0;

	entriesCount += scrCompilePub.far_function_count;

	if (entriesCount > MAX_PRECACHE_ENTRIES)
		Com_Error(ERR_DROP, "MAX_PRECACHE_ENTRIES exceeded");

	scrCompileGlob.precachescriptList = precachescriptList;
	EmitIncludeList(val.node[0]);
	EmitThreadList(val.node[1]);

	scrCompilePub.programLen = TempMalloc(0) - scrVarPub.programBuffer;
	Scr_ShutdownAllocNode();
	Hunk_ClearTempMemoryHigh();
	iassert(scrCompilePub.far_function_count == scrCompileGlob.precachescriptList - precachescriptList);
	const int far_function_count = scrCompilePub.far_function_count;

	const uint32_t includeFunctionsId = AllocObject();

	for (int i = 0; i < far_function_count; ++i)
	{
		PrecacheEntry *precachescript = &precachescriptList[i];
		const uint16_t filename = precachescript->filename;

		const uint32_t includeFileId = Scr_LoadScriptInternal(SL_ConvertToString(filename), entries, entriesCount);

		if (!includeFileId)
		{
			CompileError(precachescript->sourcePos, "Could not find script '%s'", SL_ConvertToString(filename));
			return;
		}
		SL_RemoveRefToString(filename);

		if (!precachescript->include)
		{
			continue;
		}

		for (int j = i + 1; j < far_function_count; ++j)
		{
			const PrecacheEntry *precachescript2 = &precachescriptList[j];
			if (!precachescript2->include)
				break;
			if (precachescript2->filename == filename)
			{
				CompileError(precachescript2->sourcePos, "Duplicate #include");
				return;
			}
		}

		precachescript->include = 0;
		value.type = VAR_CODEPOS;

		const uint32_t bankBegin = Scr_GetChildBankBegin(includeFileId);

		for (uint32_t threadPtr = FindFirstSibling(includeFileId); threadPtr; threadPtr = FindNextSibling(bankBegin, threadPtr))
		{
			const VariableValue pos = Scr_EvalVariable(includeFileId, threadPtr);
			const uint16_t name = GetVariableName(includeFileId, threadPtr);

			const uint32_t posId = FindVariable(fileId, name);
			if (posId)
				CheckFunctionNotDefined(fileId, posId, name, precachescript->sourcePos);

			const uint32_t includePosId = GetVariable(includeFunctionsId, name);
			CheckFunctionNotDefined(includeFunctionsId, includePosId, name, precachescript->sourcePos);

			value.u = GetVariableValueAddress(includeFileId, threadPtr)->u;
			SetNewVariableValue(includeFunctionsId, includePosId, &value);

			LinkThreadCalls(GetObject(fileCountId, GetVariable(fileCountId, name)), &pos, true);
			RemoveVariable(fileCountId, name);
		}
	}

	ClearObject(includeFunctionsId);
	RemoveRefToEmptyObject(includeFunctionsId);

	LinkThread(fileId, fileCountId);
	loaded.type = VAR_INTEGER;
	SetVariableValue(scrCompilePub.loadedscripts, scriptId, &loaded);
}
