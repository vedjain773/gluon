#include "nodes/Expression.hpp"

Value *IntExpr::codegen(CodegenVis &cdgvis) {
    return ConstantInt::Create(infType, Val);
}

Value *CharExpr::codegen(CodegenVis &cdgvis) {
    return ConstantInt::Create(infType, character);
}

Value *InitList::codegen(CodegenVis &cdgvis) {
    ArrayLit *arrlit = ArrayLit::Create(infType);

    for (auto &expr: exprs) {
        Value *value = expr->codegen(cdgvis);
        arrlit->addValue(value);
    }

    return arrlit;
};

Value *VarExpr::codegen(CodegenVis &cdgvis) {
    IRBuilder *Bldr = (cdgvis.builder).get();
    AllocaInst *alloca = cdgvis.lookup(Name);
    if (isArrayType(infType)) return alloca;

    if (!alloca) return nullptr;
    return Bldr->createLoad(alloca->getValType(), alloca, Name);
}

Value *VarExpr::emitPtr(CodegenVis &cdgvis) {
    AllocaInst *alloca = cdgvis.lookup(Name);

    if (!alloca) return nullptr;
    return alloca;
}

Value *DerefExpr::codegen(CodegenVis &cdgvis) {
    IRBuilder *Bldr = (cdgvis.builder).get();
    Value *ptr = emitPtr(cdgvis);

    if (isArrayType(infType)) return ptr;

    TypeKind *type = expr->infType->to;
    return Bldr->createLoad(type, ptr, "deref");
}

Value *DerefExpr::emitPtr(CodegenVis &cdgvis) {
    return expr->codegen(cdgvis);
}

Value *AddressExpr::codegen(CodegenVis &cdgvis) {
    return expr->emitPtr(cdgvis);
}

Value *SizeOfExpr::codegen(CodegenVis &cdgvis) {
    return ConstantInt::Create(getType("int"), argType->size);
}

Value *CastExpr::codegen(CodegenVis &cdgvis) {
    IRBuilder *Bldr = (cdgvis.builder).get();
    Value *val = expr->codegen(cdgvis);

    if (from->size < to->size) {
        return Bldr->createZExt(val, to, "zext");
    } else if (from->size > to->size) {
        return Bldr->createTrunc(val, to, "trunc");
    } else {
        return nullptr;
    }
}

Value *UnaryExpr::codegen(CodegenVis &cdgvis) {
    IRBuilder *Bldr = (cdgvis.builder).get();
    Value *val = Operand->codegen(cdgvis);

    switch (Op) {
        case Operators::MINUS: {
            return Bldr->createNeg(val, "neg");
        } break;

        case Operators::BANG: {
            return Bldr->createNot(val, "not");
        } break;

        default: {
            return val;
        }
    }
}

Value *BinaryExpr::codegen(CodegenVis &cdgvis) {
    Value *left = LHS->codegen(cdgvis);
    Value *right = RHS->codegen(cdgvis);

    if (!left || !right) return nullptr;

    if (isPointerType(LHS->infType) || isArrayType(LHS->infType)) {
        return cdgvis.handlePtrArith({left, right, Op, LHS->infType->to});
    } else {
        return cdgvis.handleBinOp({left, right, Op, infType});
    }    
}

Value *AssignExpr::codegen(CodegenVis &cdgvis) {
    IRBuilder *Bldr = (cdgvis.builder).get();

    Value *addr = LHS->emitPtr(cdgvis);
    Value *exprVal = RHS->codegen(cdgvis);

    Bldr->createStore(exprVal, addr);
    return exprVal;
}

Value *EmptyExpr::codegen(CodegenVis &cdgvis) {
    return nullptr;
}

Value *CallExpr::codegen(CodegenVis &cdgvis) {
    IRBuilder *Bldr = (cdgvis.builder).get();

    std::vector<Value *> argVals;

    for (unsigned i = 0, e = args.size(); i != e; ++i) {
        argVals.push_back(args[i]->codegen(cdgvis));
        if (!argVals.back()) return nullptr;
    }

    if (isBuiltIn) {
        std::optional<BuiltIn> biOpt = getBuiltIn(callee); 
        if (biOpt.has_value()) return Bldr->createBuiltIn(argVals, *biOpt, "builtin");
        else return nullptr;
    }

    Module *module = (cdgvis.module).get();
    Func *calleefunc = module->getFunc(callee);

    if (!calleefunc) return nullptr;
    if (calleefunc->getArgs().size() != args.size()) return nullptr;
 
    return Bldr->createCall(calleefunc, argVals, "calltmp");
}
