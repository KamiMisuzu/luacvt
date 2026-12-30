#pragma once

#include "luacvt/ast.hpp"

#include <string>
#include <vector>

namespace luacvt {

enum class IROp {
    Nop, ConstNil, ConstBool, ConstNumber, ConstString,
    LoadLocal, StoreLocal, LoadGlobal, StoreGlobal,
    Unary, Binary, Call, GetTable, SetTable, NewTable, SetTableField,
    Jump, Branch, Label, Return
};

struct IRInst {
    IROp op = IROp::Nop;
    int dest = -1;
    int a = -1;
    int b = -1;
    int c = -1;
    int imm = 0;
    double number = 0.0;
    std::string text;
};

struct IRFunction {
    std::string name;
    int id = -1;
    int nlocals = 0;
    std::vector<IRInst> insts;
};

struct IRModule {
    std::vector<IRFunction> functions;
};

IRModule lower_to_ir(const Chunk& chunk);
std::string dump_ir(const IRModule& module);

}  // namespace luacvt
