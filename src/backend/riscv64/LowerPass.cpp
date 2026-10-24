#include "backend/riscv64/LowerPass.hpp"
#include <iostream>

using namespace RISCV;

LowerPass::LowerPass(Module *module) :
    module(module),
    mmod(mModule::Create(*module)),
    currentRegNo(0) {}

mModule *LowerPass::getModule() {
    return mmod;
}

void LowerPass::lower() {
    for (auto &func : module->getFuncs()) {
        lowerFunc(func.get());
        reset();
    }
}

void LowerPass::lowerFunc(Func *func) {
    auto mfunc = std::make_unique<mFunc>(*func, mmod);
    currFunc = mfunc.get();

    mmod->appendFunc(std::move(mfunc));

    for (auto &bb : func->getBlocks()) {
        auto mblock = std::make_unique<mBlock>(*bb, currFunc);
        blockMap.insert({bb.get(), mblock.get()});
        currFunc->appendBlock(std::move(mblock));
    }
    
    std::vector<Arg*> &args = func->getArgs();
    mBlock *entry = currFunc->getEntryBlock();
    currBlock = entry;

    for (auto &arg: args) {
        mOperand *sec = handleAddr(arg); 
        mOperand *argReg = insertReg(arg);
        
        Code opc = sec->getOpkind() == OpKind::PhysicalReg ? Code::MV : Code::LD;

        emit(opc, {argReg, sec});
    }

    auto mEpi = std::make_unique<mBlock>("epi", currFunc);
    currFunc->appendBlock(std::move(mEpi));

    for (auto &bb : func->getBlocks())
        lowerBlock(bb.get());
}

void LowerPass::lowerBlock(BasicBlock *bb) {
    currBlock = blockMap[bb];

    for (auto &pred : bb->getPredecessors())
        currBlock->addPred(blockMap[pred]);
    for (auto &inst : bb->getInsts())
        lowerInst(inst.get());
}

void LowerPass::lowerInst(Inst *inst) {
    switch (inst->getOpCode()) {
        case OpCode::NOT:
        case OpCode::NEG:
            handleUnaryOp(inst, inst->getOpCode());
            break;

        case OpCode::ADD:
        case OpCode::SUB:
        case OpCode::MUL:
        case OpCode::DIV:
        case OpCode::REM:
            handleBinOp(inst, inst->getOpCode());
            break;

        case OpCode::LT:
        case OpCode::GT:
        case OpCode::LTE:
        case OpCode::GTE:
        case OpCode::EQ:
        case OpCode::NEQ:
            handleCmpOp(inst, inst->getOpCode());
            break;

        case OpCode::ZEXT:
            handleZext(inst);
            break;

        case OpCode::TRUNC:
            handleTrunc(inst);
            break;

        case OpCode::ALLOCA:
            handleAlloca(inst);
            break;

        case OpCode::GEP:
            handleGEP(inst);
            break;

        case OpCode::LOAD:
            handleLoad(inst);
            break;

        case OpCode::STORE:
            handleStore(inst);
            break;

        case OpCode::BR:
            handleUBr(inst);
            break;

        case OpCode::BRC:
            handleCBr(inst);
            break;

        case OpCode::RET:
            handleRet(inst);
            break;

        case OpCode::PHI: 
            handlePHI(inst);
            break;

        case OpCode::CALL:
            handleCall(inst);
            break;

        default:
            return;
    }
}

//---

mOperand *LowerPass::materialize(mOperand *oper) {
    OpKind opkind = oper->getOpkind();

    if (opkind == OpKind::Immediate || opkind == OpKind::MemOperand) {
        TypeKind *type = oper->getType();
        mOperand *virtReg = newVirtReg(type);
        emit(Code::LI, {virtReg, oper});

        return virtReg;
    }

    return oper;
}

//---

mOperand *LowerPass::insertReg(Value *value) {
    if (virtualRegTable.count(value)) return virtualRegTable[value];

    VirtReg *virtReg = newVirtReg(value->getType());
    virtualRegTable.insert({value, virtReg});

    return virtReg;
}

//---

mOperand *LowerPass::handleValue(Value *value) {
    switch (value->getValueKind()) {
        case ValueKind::Constant: {
            ConstantInt *cint = dynamic_cast<ConstantInt *>(value);
            uint64_t cvalue = cint->getValue();

            return Immediate::Create(cvalue, value->getType());
        } break;

        case ValueKind::Instruction:
        case ValueKind::Argument: {
            return insertReg(value);
        } break;
        
        default:
            return nullptr;
    }
}

mOperand *LowerPass::handleAddr(Value *value) {

    auto getReg = [&](Arg *arg) {
        unsigned argNo = arg->getArgNo();

        if (argNo > 7) {
            TypeKind *type = value->getType();
            MemOperand *mem = MemOperand::Create(type, Reg::S0, (argNo - 8) * 8); 
                        
            return dynamic_cast<mOperand*>(mem);
        } 

        Reg reg = static_cast<Reg>(10 + argNo);
        return dynamic_cast<mOperand*>(getPhyReg(reg));
    };

    if (stackSlotTable.count(value) != 0) return stackSlotTable[value];
    else if (virtualRegTable.count(value) != 0) return virtualRegTable[value];
    else if (Arg *arg = dynamic_cast<Arg*>(value)) return getReg(arg);
    else return nullptr;
}

//---

void LowerPass::handleUnaryOp(Inst *inst, const OpCode &code) {
    UnaryInst *uinst = dynamic_cast<UnaryInst *>(inst);
    bool isWord = inst->getType()->size == 4;

    mOperand *oper = materialize(handleValue(uinst->getUnaryOper()));
    mOperand *result = insertReg(inst);

    Code opc = code == OpCode::NEG ? (isWord ? Code::NEGW : Code::NEG) : Code::SEQZ;
    emit(opc, {result, oper});
}

//---

void LowerPass::handleBinOp(Inst *inst, const OpCode &code) {
    Value *lhs = inst->getOperand(0);
    Value *rhs = inst->getOperand(1);

    if (lhs == nullptr || rhs == nullptr) return;

    mOperand *lhsVirtReg = materialize(handleValue(lhs));
    mOperand *rhsVirtReg = materialize(handleValue(rhs));

    mOperand *result = insertReg(inst);
    emit(getCode(code, inst->getType()), {result, lhsVirtReg, rhsVirtReg});
}

//---

void LowerPass::handleCmpOp(Inst *inst, const OpCode &code) {
    Value *lhs = inst->getOperand(0);
    Value *rhs = inst->getOperand(1);

    if (lhs == nullptr || rhs == nullptr) return;

    mOperand *lhsVirtReg = materialize(handleValue(lhs));
    mOperand *rhsVirtReg = materialize(handleValue(rhs));

    Code codes[2];

    switch (code) {
        case OpCode::LT:
        case OpCode::GT:
            codes[0] = getCode(code);
            break;

        case OpCode::LTE:
        case OpCode::GTE: {
            codes[0] = code == OpCode::LTE ? Code::SGT : Code::SLT;
            codes[1] = Code::SEQZ;
        } break;

        case OpCode::EQ:
        case OpCode::NEQ: {
            codes[0] = Code::SUB;
            codes[1] = code == OpCode::EQ ? Code::SEQZ : Code::SNEZ;
        } break;

        default: {
        }
    }

    bool isLG = code == OpCode::LT || code == OpCode::GT;
    mOperand *subResult = isLG ? insertReg(inst) : newVirtReg(lhs->getType());
    mOperand *result = isLG ? nullptr : insertReg(inst);

    emit(codes[0], {subResult, lhsVirtReg, rhsVirtReg});

    if (isLG) return;

    emit(codes[1], {result, subResult});
}

//---

void LowerPass::handleZext(Inst *inst) {
    Value *val = inst->getOperand(0);
    unsigned valTypeSize = val->getType()->size;

    mOperand *res = insertReg(inst);
    mOperand *src = materialize(handleValue(val));

    Code opc;
    switch (valTypeSize) {
        case 1: opc = Code::ZEXT_B;
        break;

        case 2: opc = Code::ZEXT_H;
        break;

        case 4: opc = Code::ZEXT_W;
        break;

        default: opc = Code::MV;
    }

    emit(opc, {res, src});
}

//---

void LowerPass::handleTrunc(Inst *inst) {
    Value *val = inst->getOperand(0);

    mOperand *res = insertReg(inst);
    mOperand *src = materialize(handleValue(val));

    emit(Code::MV, {res, src});
}

//---

void LowerPass::handleAlloca(Inst *inst) {
    AllocaInst *ainst = dynamic_cast<AllocaInst *>(inst);

    TypeKind *type = ainst->getValType();
    unsigned id = currFunc->getNextSlotId();

    StackSlot *slot = StackSlot::Create(id, type);
    stackSlotTable.insert({inst, slot});
    currFunc->insertSlot(slot);
}

//---

void LowerPass::handleGEP(Inst *inst) {
    GEPInst *gepInst = dynamic_cast<GEPInst *>(inst);
    TypeKind *intType = getType("int");

    Value *ptr = gepInst->getPointerOp();
    std::vector<Value *> indices = gepInst->getIndices();

    // Get base address
    mOperand *val = genAddr(ptr);

    // Calculate offset
    unsigned numIndices = gepInst->getNumIndices();
    TypeKind *currType = gepInst->getSrcType();

    unsigned coff = 0;
    mOperand *offset = getPhyReg(Reg::ZERO);
    
    unsigned i = 0;
    for (; i < numIndices; i++) {
        Value *index = indices[i];
        ConstantInt *cidx = dynamic_cast<ConstantInt*>(index);

        if (cidx == nullptr) break;
        coff += cidx->getValue() * currType->size;

        currType = currType->to;
    }

    if (i != 0) offset = materialize(Immediate::Create(coff, intType));

    for (; i < numIndices; i++) {
        mOperand *index = materialize(handleValue(indices[i]));
        mOperand *sizeImm = materialize(Immediate::Create(currType->size, intType));

        mOperand *mulres = genOpInst(Code::MUL, {index, sizeImm}, intType);
        mOperand *addres = genOpInst(Code::ADD, {offset, mulres}, intType);

        offset = addres;
        currType = currType->to;
    }

    mOperand *newAddr = insertReg(inst);
    emit(Code::ADD, {newAddr, val, offset});
}

//---

void LowerPass::handleLoad(Inst *inst) {
    LoadInst *loadInst = dynamic_cast<LoadInst *>(inst);
    insertReg(inst);

    mOperand *loadTo = virtualRegTable[inst];
    mOperand *loadFrom = handleAddr(loadInst->getValue());

    Code opc = getLoadCode(loadTo);
    emit(opc, {loadTo, loadFrom});
}

//---

void LowerPass::handleStore(Inst *inst) {
    StoreInst *storeInst = dynamic_cast<StoreInst *>(inst);
    Value *value = storeInst->getValue();
    Value *dest = storeInst->getDest();

    if (value->getValueKind() == ValueKind::Aggregate) {
        handleStoreAggr(value, dest);
        return;
    } 

    mOperand *storeVal = nullptr;

    if (isPointerType(value->getType())) storeVal = genAddr(value);
    else storeVal = materialize(handleValue(value));

    mOperand *storeTo = handleAddr(dest);

    Code opc = getStoreCode(storeVal);
    emit(opc, {storeVal, storeTo});
}

//---

void LowerPass::flattenLit(std::vector<Value*> &flatArr, Value *lit) {
    TypeKind *type = lit->getType();
    unsigned numOfElements = getNumElements(type);

    ArrayLit *arrlit = dynamic_cast<ArrayLit*>(lit);

    if (!isArrayType(type->to)) {
        for (unsigned i = 0; i < numOfElements; i++)
            flatArr.push_back(arrlit->getValue(i));
    } else {
        for (unsigned i = 0; i < numOfElements; i++)
            flattenLit(flatArr, arrlit->getValue(i));
    }
}

void LowerPass::handleStoreAggr(Value *value, Value *dest) {
    mOperand *val = genAddr(dest);
    std::vector<Value *> flatArr;

    flattenLit(flatArr, value);
    TypeKind *base = flatArr.front()->getType();
    unsigned offset = 0, baseSize = base->size;

    TypeKind *ptrType = getType("int*");
    TypeKind *intType = getType("int");

    for (unsigned i = 0; i < flatArr.size(); i++) {
        mOperand *res = newVirtReg(ptrType); 
        Immediate *off = Immediate::Create(offset, intType);
        emit(Code::ADDI, {res, val, off});
        
        mOperand *sVal = materialize(handleValue(flatArr[i])); 
        Code opc = getStoreCode(sVal);
        emit(opc, {sVal, res});

        offset += baseSize;
    }
}

//---

void LowerPass::handlePHI(Inst *inst) {
    PHINode *phi = dynamic_cast<PHINode*>(inst);
    mOperand *res = insertReg(inst);

    std::vector<std::pair<Value*, BasicBlock*>> &opairs = phi->getPairs();
    std::vector<std::pair<mOperand*, mBlock*>> pairs;

    for (auto &[value, bblock]: opairs) {
        mOperand *oper = handleValue(value);
        mBlock *block = blockMap[bblock];

        pairs.push_back(std::make_pair(oper, block));
    }

    emitPhi(res, pairs);
}

//---

void LowerPass::handleRet(Inst *inst) {
    Value *value = inst->getOperand(0);
    if (value == nullptr) return;

    mOperand *operand = handleValue(value);
    Code opc = operand->getOpkind() == OpKind::Immediate ? Code::LI : Code::MV;

    emit(opc, {getPhyReg(Reg::A0), operand});

    emitBr(Code::J, nullptr, getEpilogue());
    emitRet();
}

void LowerPass::handleCall(Inst *inst) {
    CallInst *callinst = dynamic_cast<CallInst*>(inst);
    std::vector<Value *> &args = inst->getOperands(); 

    std::string funcName;

    if (callinst == nullptr) {
        BuiltInInst *biInst = dynamic_cast<BuiltInInst*>(inst);
        BuiltIn &biKind = biInst->getKind();
        funcName = getBuiltInName(biKind);
        
        dispatch(biKind);
    } else {
        funcName = callinst->getCallee()->getName();
    }

    emitArgs(args);
    emitCall(funcName, args.size());
    mOperand *result = insertReg(inst);

    emit(Code::MV, {result, getPhyReg(Reg::A0)});
}

//---

void LowerPass::handleUBr(Inst *inst) {
    UnCondBrInst *brinst = dynamic_cast<UnCondBrInst *>(inst);

    mBlock *jBlock = blockMap[brinst->getThenBlock()];

    emitBr(Code::J, nullptr, jBlock);
}

void LowerPass::handleCBr(Inst *inst) {
    CondBrInst *brinst = dynamic_cast<CondBrInst *>(inst);

    Value *condVal = brinst->getCond();

    mBlock *thenBlock = blockMap[brinst->getThenBlock()];
    mBlock *elseBlock = blockMap[brinst->getElseBlock()];

    mOperand *cond = materialize(handleValue(condVal));

    emitBr(Code::BNEZ, cond, thenBlock);
    emitBr(Code::J, nullptr, elseBlock);
}

//---

VirtReg *LowerPass::newVirtReg(TypeKind *type) {
    return VirtReg::Create(currentRegNo++, type);
}

PhyReg *LowerPass::getPhyReg(const Reg &reg) {
    if (phyregMap.count(reg) != 0) return phyregMap[reg];

    phyregMap.insert({reg, PhyReg::Create(reg)});
    return phyregMap[reg];
}

void LowerPass::emit(const Code &code, std::initializer_list<mOperand *> opers) {
    std::vector<mOperand *> opersVec(opers);

    auto inst = std::make_unique<mInst>(code, currBlock, opersVec);
    currBlock->appendInst(std::move(inst));
}

void LowerPass::emitBr(const Code &code, mOperand *oper, mBlock *block) {
    auto inst = std::make_unique<mBrInst>(code, currBlock, oper, block);
    currBlock->appendInst(std::move(inst));
}

void LowerPass::emitArgs(std::vector<Value*> args) {
    unsigned aId = 10;

    for (auto &arg: args) {
        TypeKind *argType = arg->getType();
        unsigned argNo = aId - 10;
        mOperand *oper;

        if (isPointerType(argType)) oper = genAddr(arg);
        else oper = handleValue(arg);

        if (argNo < 8) {
            Reg reg = static_cast<Reg>(aId);
            Code opc = oper->getOpkind() == OpKind::VirtualReg ? Code::MV : Code::LI;

            emit(opc, {getPhyReg(reg), oper});
        } else {
            mOperand *mat = materialize(oper);

            MemOperand *mem = MemOperand::Create(argType, Reg::SP, (argNo - 8) * 8);
            currFunc->addStackArg();
            emit(Code::SD, {mat, mem});
        }
        
        aId++;
    }
}

void LowerPass::emitCall(const std::string &name, unsigned numArgs) {
    auto inst = std::make_unique<mCallInst>(currBlock, name, numArgs);
    currBlock->appendInst(std::move(inst));
}

void LowerPass::emitPhi(mOperand *inst, std::vector<std::pair<mOperand*, mBlock*>> pairs) {
    auto phinst = std::make_unique<mPhiInst>(inst, currBlock, pairs);
    currBlock->appendInst(std::move(phinst));
}

void LowerPass::emitRet() {
    mBlock *endBlock = nullptr;

    if (!currFunc->getNeedsFrame()) {
        endBlock = currBlock;
    } else {
        endBlock = getEpilogue();
        endBlock->remRet();
    }

    std::vector<mOperand *> retOpers = {};
    auto inst = std::make_unique<mInst>(Code::RET, endBlock, retOpers);
    endBlock->appendInst(std::move(inst)); 
}

mOperand *LowerPass::genOpInst(const Code &code, std::initializer_list<mOperand *> opers,
                               TypeKind *type) {
    mOperand *result = newVirtReg(type);
    std::vector<mOperand *> newOpers = {result};

    newOpers.insert(newOpers.end(), opers);
    auto inst = std::make_unique<mInst>(code, currBlock, newOpers);
    currBlock->appendInst(std::move(inst));

    return result;
}

mOperand *LowerPass::genAddr(Value *value) {
    mOperand *addr = handleAddr(value);
    if (addr->getOpkind() != OpKind::MemOperand) return addr;

    mOperand *addrHolder = newVirtReg(value->getType());
    emit(Code::P_LA, {addrHolder, addr});
    return addrHolder;
}

void LowerPass::dispatch(const BuiltIn &kind) {
    switch (kind) {
        case BuiltIn::WRITE: genSys(64);
        break;

        case BuiltIn::EXIT: genSys(93);
        break;
    }
}

mFunc *LowerPass::genSys(int num) {
    if (builtIns.count(num) != 0) return builtIns[num];

    std::string funcName;
    TypeKind *intType = getType("int"); 
    
    switch (num) {
        case 64: funcName = "__builtin_write";
        break;

        case 93: funcName = "__builtin_exit";
        break;

        default: return nullptr;
    }

    auto func = std::make_unique<mFunc>(funcName, mmod);
    func->setNeedsFrame(false);
    mFunc *funcRaw = func.get();
    
    builtIns.insert({num, funcRaw});

    auto block = std::make_unique<mBlock>("entry", funcRaw);
    
    mBlock *currblock = currBlock;
    mFunc *currfunc = currFunc;
    
    currBlock = block.get();
    currFunc = funcRaw;

    emit(Code::LI, {getPhyReg(Reg::A7), Immediate::Create(num, intType)});
    emit(Code::ECALL, {});
    emitRet();

    func->appendBlock(std::move(block));
    mmod->appendFunc(std::move(func));

    currFunc = currfunc;
    currBlock = currblock;

    return funcRaw;
}

mBlock *LowerPass::getEpilogue() {
    mBlock *epiBlock = currFunc->getBlocks().back().get();
    return epiBlock->getName() == "epi" ? epiBlock : nullptr;
}

void LowerPass::reset() {
    blockMap.clear();
    virtualRegTable.clear();
    stackSlotTable.clear();
}

//---

void LowerPass::print(std::ostream &os) {
    mmod->print(os);
}

//---

Code RISCV::getCode(const OpCode &opc) {
    switch (opc) {
        case OpCode::ADD:
            return Code::ADD;
        case OpCode::SUB:
            return Code::SUB;
        case OpCode::MUL:
            return Code::MUL;
        case OpCode::DIV:
            return Code::DIV;
        case OpCode::REM:
            return Code::REM;
        case OpCode::LT:
            return Code::SLT;
        case OpCode::GT:
            return Code::SGT;
        default:
            return Code::NOP;
    }
}

Code RISCV::getCode(const OpCode &opc, TypeKind *type) {
    bool isWord = type->size == 4;
    if (!isWord) return getCode(opc);

    switch (opc) {
        case OpCode::ADD:
            return Code::ADDW;
        case OpCode::SUB:
            return Code::SUBW;
        case OpCode::MUL:
            return Code::MULW;
        case OpCode::DIV:
            return Code::DIV;
        case OpCode::REM:
            return Code::REM;
        case OpCode::LT:
            return Code::SLT;
        case OpCode::GT:
            return Code::SGT;
        default:
            return Code::NOP;
    }
}

Code RISCV::getStoreCode(mOperand *oper) {
    TypeKind *type = oper->getType();
    std::size_t size = type == nullptr ? 8 : type->size;

    switch (size) {
        case 1:
            return Code::SB;
        case 2:
            return Code::SH;
        case 4:
            return Code::SW;
        default:
            return Code::SD;
    }
}

Code RISCV::getLoadCode(mOperand *oper) {
    TypeKind *type = oper->getType();
    std::size_t size = type == nullptr ? 8 : type->size;

    switch (size) {
        case 1:
            return Code::LB;
        case 2:
            return Code::LH;
        case 4:
            return Code::LW;
        default:
            return Code::LD;
    }
}
