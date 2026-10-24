#include "backend/riscv64/Emitter.hpp"
#include <fstream>

#define NUM_CODES 36

using namespace RISCV;

constexpr std::array<std::string, NUM_CODES> codeNames = {
    "neg",  "negw", "addi", "add",  "sub",  "mul", "div", "rem",
    "addw", "subw", "mulw", "sgt",  "slt", "seqz", "snez", "zext.b", "zext.h", "zext.w",
    "mv",   "li",   "lb",   "lh",  "la",  "lw",  "ld",  "sb",  "sh",
    "sw",   "sd",   "beqz", "bnez", "ret", "j",   "call","ecall",
    "nop",};

Emitter::Emitter(mModule *module, bool emitStart, std::ostream &os) :
    module(module),
    emitStart(emitStart),
    os(os) {}

unsigned Emitter::getId(mBlock *block) {
    unsigned id, numBlocks = blockIDs.size();
    for (id = 0; id < numBlocks; id++) {
        if (blockIDs[id] == block) return id;
    }

    return -1;
}

std::string Emitter::getInstStr(const Code &opcode) {
    return codeNames[static_cast<unsigned>(opcode)];
}

void Emitter::emitStartFunc() {
    os << ".globl _start\n";
    os << "_start:\n";
    os << "\tcall main\n\n";
}

void Emitter::emit() {
    os << ".text\n";

    if (emitStart) emitStartFunc();

    for (auto &func : module->getFuncs())
        emitFunc(func.get());
}

void Emitter::emitFunc(mFunc *func) {
    std::string funcName = func->getName();

    os << std::format(".globl {}\n", funcName);
    os << std::format(".type {0}, @function\n\n{0}:\n", funcName);

    for (auto &block : func->getBlocks())
        blockIDs.push_back(block.get());

    for (auto &block : func->getBlocks())
        emitBlock(block.get());
}

void Emitter::emitBlock(mBlock *block) {
    os << std::format(".LBB{}:\n", getId(block));

    for (auto &inst : block->getInsts()) {
        os << "  ";
        emitInst(inst.get());
        os << "\n";
    }

    os << '\n';
}

void Emitter::emitInst(mInst *inst) {
    Code opc = inst->getOpCode();
    
    unsigned opid = static_cast<unsigned>(opc);
    if (opid > NUM_CODES - 1) return;

    os << std::format("{} ", getInstStr(opc));

    unsigned numOpers = inst->getNumOperands();
    for (unsigned i = 0; i < numOpers; i++) {
        emitOper(inst->getOperand(i));

        if (i != numOpers - 1) os << ", ";
    }

    emitBr(inst, opc);
    emitCall(inst);
}

void Emitter::emitBr(mInst *inst, Code opc) {
    mBrInst *mbrinst = dynamic_cast<mBrInst *>(inst);
    if (mbrinst != nullptr) {
        if (opc != Code::J) os << ", ";

        os << std::format(".LBB{}", getId(mbrinst->getBlock()));
    }
}

void Emitter::emitCall(mInst *inst) {
    mCallInst *mcallinst = dynamic_cast<mCallInst *>(inst);
    if (mcallinst != nullptr) {
        os << mcallinst->getFunc()->getName();
    }
}

void Emitter::emitOper(mOperand *oper) {
    if (oper == nullptr) return;

    switch (oper->getOpkind()) {
        case OpKind::Immediate: {
            Immediate *imm = dynamic_cast<Immediate *>(oper);
            os << imm->getImmValue();
        } break;

        case OpKind::MemOperand: {
            MemOperand *mem = dynamic_cast<MemOperand *>(oper);
            os << std::format("{}({})", mem->getOffset(), regToStr(mem->getBase()));
        } break;

        case OpKind::PhysicalReg: {
            PhyReg *phy = dynamic_cast<PhyReg *>(oper);
            os << regToStr(phy->getReg());
        } break;

        default:
            return;
    }
}
