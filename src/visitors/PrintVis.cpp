#include "nodes/Expression.hpp"
#include "nodes/ExternalDecl.hpp"
#include "nodes/Function.hpp"
#include "nodes/Program.hpp"
#include "nodes/Statement.hpp"
#include "utils/Error.hpp"
#include "visitors/Visitor.hpp"

#include <format>
#include <cstddef>
#include <iostream>

using size_t = std::size_t;

void PrintVisitor::visitIntExpr(IntExpr &intexpr) {
    std::cout << std::format("Int[{}]\n", intexpr.Val);
}

void PrintVisitor::visitCharExpr(CharExpr &charexpr) {
    std::cout << std::format("Char[{}]\n", charexpr.character);
}

void PrintVisitor::visitInitList(InitList &initlist) {
    std::cout << "InitList\n";

    const size_t numInitMembers = initlist.exprs.size();    
    for (size_t i = 0; i < numInitMembers; i++) {
        child(*initlist.exprs[i], i == numInitMembers - 1);
    }
}

void PrintVisitor::visitVarExpr(VarExpr &varexpr) {
    std::cout << std::format("Var[{}]\n", varexpr.Name);
}

void PrintVisitor::visitCallExpr(CallExpr &callexpr) {
    std::cout << std::format("Call[{}]\n", callexpr.callee);
    
    const size_t numArgs = callexpr.args.size();
    for (size_t i = 0; i < numArgs; i++) {
        child(*callexpr.args[i], i == numArgs - 1);
    }
}

void PrintVisitor::visitCastExpr(CastExpr &castexpr) {
    std::cout << "Cast[]\n";

    child(*castexpr.expr, true);
}

void PrintVisitor::visitDerefExpr(DerefExpr &derefexpr) {
    std::cout << "Deref[*]\n";

    child(*derefexpr.expr, true);
}

void PrintVisitor::visitAddressExpr(AddressExpr &addressexpr) {
    std::cout << "Address[&]\n";

    child(*addressexpr.expr, true);
}

void PrintVisitor::visitSizeOfExpr(SizeOfExpr &sizeofexpr) {
    std::cout << std::format("Sizeof[{}]\n", sizeofexpr.argType->name);
}

void PrintVisitor::visitUnaryExpr(UnaryExpr &unaryexpr) {
    std::cout << std::format("Unary[{}]\n", getOpStr(unaryexpr.Op));

    child(*unaryexpr.Operand, true);
}

void PrintVisitor::visitBinaryExpr(BinaryExpr &binexpr) {
    std::cout << std::format("Binary[{}]\n", getOpStr(binexpr.Op));

    child(*binexpr.LHS, false);
    child(*binexpr.RHS, true);
}

void PrintVisitor::visitAssignExpr(AssignExpr &assignexpr) {
    std::cout << "Assign[=]\n";
    
    child(*assignexpr.LHS, false);
    child(*assignexpr.RHS, true);
}

void PrintVisitor::visitEmptyExpr(EmptyExpr &emptyexpr) {
    // ignore
}

void PrintVisitor::visitExprStmt(ExprStmt &exprstmt) {
    std::cout << "Stmt[Expr]\n";

    child(*exprstmt.expression, true);
}

void PrintVisitor::visitBlockStmt(BlockStmt &blockstmt) {
    std::cout << "Stmt[Block]\n";

    const size_t numStmts = blockstmt.statements.size();
    for (size_t i = 0; i < numStmts; i++) {
        auto stmt = blockstmt.statements[i].get();
        if (stmt) child(*stmt, i == numStmts - 1); 
    }
}

void PrintVisitor::visitIfStmt(IfStmt &ifstmt) {
    std::cout << "Stmt[If]\n";

    bool isElse = ifstmt.elseStmt != nullptr;

    child(*ifstmt.condition, false);
    child(*ifstmt.body, !isElse);

    if (isElse) child(*ifstmt.elseStmt, true);
}

void PrintVisitor::visitElseStmt(ElseStmt &elsestmt) {
    std::cout << "Stmt[Else]\n";

    child(*elsestmt.body, true);
}

void PrintVisitor::visitWhileStmt(WhileStmt &whilestmt) {
    std::cout << "Stmt[While]\n";

    child(*whilestmt.condition, false);
    child(*whilestmt.body, true);
}

void PrintVisitor::visitBreakStmt(BreakStmt &breakstmt) {
    std::cout << "Stmt[Break]\n";
}

void PrintVisitor::visitContinueStmt(ContinueStmt &continuestmt) {
    std::cout << "Stmt[Continue]\n";
}

void PrintVisitor::visitReturnStmt(ReturnStmt &returnstmt) {
    std::cout << "Stmt[Return]\n";
    
    child(*returnstmt.retExpr, true);
}

void PrintVisitor::visitDeclStmt(DeclStmt &declstmt) {
    std::cout << std::format("Stmt[Declare - {}]\n", declstmt.name);

    if (auto &declExpr = declstmt.expression) child(*declExpr, true);
}

void PrintVisitor::visitEmptyStmt(EmptyStmt &emptystmt) {
    std::cout << "\n";
}

void PrintVisitor::visitParameter(Parameter &parameter) {
    std::cout << std::format("Param[{}: {}]\n", parameter.name, parameter.type->name);
}

void PrintVisitor::visitPrototype(Prototype &prototype) {
    std::cout << "Proto\n";

    const size_t numParams = prototype.paramList.size();
    for (size_t i = 0; i < numParams; i++) {
        child(*prototype.paramList[i], i == numParams - 1);
    }
}

void PrintVisitor::visitFuncDef(FuncDef &funcdef) {
    std::cout << std::format("FuncDef[{}]\n", funcdef.prototype->funcName);

    child(*funcdef.prototype, false);
    child(*funcdef.funcBody, true);
}

void PrintVisitor::visitProgram(Program &program) {
    const size_t numEDecls = program.root.size();
    for (size_t i = 0; i < numEDecls; i++) {
        child(*program.root[i], i == numEDecls - 1);
    }
}
