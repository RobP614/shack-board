#include "minire.h"

#include <stdint.h>
#include <string.h>

#include <vector>

// Compiles the pattern to a small Thompson NFA (a Pike-VM style instruction list) and simulates it as a state set,
// one input character at a time. Stack use is bounded by the pattern's group nesting (parse/compile only), never by
// the input length, and the only heap allocations are a few vectors sized once per call. With no backreferences the
// set simulation is exact, and it runs in O(len x states).

namespace {

const size_t MAX_INSNS = 2048;   // compiled NFA cap; a bigger pattern counts as invalid
const int MAX_DEPTH = 32;        // group nesting cap (bounds parser/compiler recursion)
const int MAX_COUNT = 1000;      // largest {n,m} bound accepted

// ------------------------------------------------------------------ AST
struct Node {
  enum Kind { Char, Any, Class, Group, Start, End } kind = Char;
  char c = 0;
  int cls = -1;                            // Class: index into Parser::classes
  std::vector<std::vector<Node>> alts;     // Group
  int min = 1, max = 1;                    // max -1 = unbounded
};
using Seq = std::vector<Node>;

struct CharClass {
  std::vector<char> ranges;   // pairs of (lo, hi)
  bool neg = false;
  bool has(char ch) const {
    bool in = false;
    for (size_t i = 0; i + 1 < ranges.size(); i += 2)
      if (ch >= ranges[i] && ch <= ranges[i + 1]) in = true;
    return in != neg;
  }
};

struct Parser {
  explicit Parser(const char *pat) : p(pat) {}
  const char *p;
  std::vector<CharClass> classes;
  bool ok = true;
  int depth = 0;

  bool parseInt(int &out) {
    if (*p < '0' || *p > '9') return false;
    out = 0;
    while (*p >= '0' && *p <= '9') {
      out = out * 10 + (*p++ - '0');
      if (out > MAX_COUNT) return false;
    }
    return true;
  }

  std::vector<Seq> alternatives() {
    std::vector<Seq> alts(1);
    while (ok && *p && *p != ')') {
      if (*p == '|') {
        p++;
        alts.emplace_back();
        continue;
      }
      Node n;
      if (!atom(n)) {
        ok = false;
        break;
      }
      quantifier(n);
      alts.back().push_back(std::move(n));
    }
    return alts;
  }

  bool atom(Node &n) {
    const char ch = *p++;
    switch (ch) {
      case '^': n.kind = Node::Start; return true;
      case '$': n.kind = Node::End; return true;
      case '.': n.kind = Node::Any; return true;
      case '(':
        if (++depth > MAX_DEPTH) return false;
        n.kind = Node::Group;
        if (p[0] == '?' && p[1] == ':') p += 2;   // non-capturing group: same thing here
        n.alts = alternatives();
        depth--;
        if (!ok || *p != ')') return false;
        p++;
        return true;
      case '[': {
        n.kind = Node::Class;
        CharClass cc;
        if (*p == '^') {
          cc.neg = true;
          p++;
        }
        bool first = true;
        while (*p && (*p != ']' || first)) {
          first = false;
          char lo = *p++;
          if (lo == '\\') {
            if (!*p) return false;
            lo = *p++;
          }
          char hi = lo;
          if (*p == '-' && p[1] && p[1] != ']') {
            p++;
            hi = *p++;
            if (hi == '\\') {
              if (!*p) return false;
              hi = *p++;
            }
          }
          if (hi < lo) return false;
          cc.ranges.push_back(lo);
          cc.ranges.push_back(hi);
        }
        if (*p != ']') return false;
        p++;
        n.cls = (int)classes.size();
        classes.push_back(std::move(cc));
        return true;
      }
      case '\\':
        if (!*p) return false;
        n.kind = Node::Char;
        n.c = *p++;
        if (n.c == 'd') {   // \d
          CharClass cc;
          cc.ranges.push_back('0');
          cc.ranges.push_back('9');
          n.kind = Node::Class;
          n.cls = (int)classes.size();
          classes.push_back(std::move(cc));
        }
        return true;
      case ')': case '*': case '+': case '?': case '{': case '|': case 0: return false;
      default: n.kind = Node::Char; n.c = ch; return true;
    }
  }

  void quantifier(Node &n) {
    if (*p == '?') { n.min = 0; n.max = 1; p++; }
    else if (*p == '*') { n.min = 0; n.max = -1; p++; }
    else if (*p == '+') { n.min = 1; n.max = -1; p++; }
    else if (*p == '{') {
      p++;
      int a = 0, b = 0;
      if (!parseInt(a)) { ok = false; return; }
      b = a;
      if (*p == ',') {
        p++;
        b = -1;
        if (*p != '}' && !parseInt(b)) { ok = false; return; }
      }
      if (*p != '}' || (b >= 0 && b < a)) { ok = false; return; }
      p++;
      n.min = a;
      n.max = b;
    }
  }
};

// ------------------------------------------------------------------ NFA program
struct Insn {
  enum Op : uint8_t { Char, Any, Class, Split, Jmp, Bol, Eol, Match } op;
  char c;
  int16_t x, y;   // Split: x, y; Jmp: x; Class: x = class index
};

struct Compiler {
  std::vector<Insn> prog;
  bool ok = true;

  int emit(Insn::Op op, char c = 0, int x = 0, int y = 0) {
    if (prog.size() >= MAX_INSNS) {
      ok = false;
      return 0;
    }
    prog.push_back(Insn{op, c, (int16_t)x, (int16_t)y});
    return (int)prog.size() - 1;
  }
  int pc() const { return (int)prog.size(); }

  void alts(const std::vector<Seq> &as) {
    // split L1, next; L1: alt0; jmp end; next: split L2, next2; ... last alt
    std::vector<int> jumps;
    for (size_t i = 0; ok && i < as.size(); i++) {
      if (i + 1 < as.size()) {
        const int sp = emit(Insn::Split);
        if (!ok) return;
        prog[sp].x = (int16_t)pc();
        seq(as[i]);
        jumps.push_back(emit(Insn::Jmp));
        if (!ok) return;
        prog[sp].y = (int16_t)pc();
      } else {
        seq(as[i]);
      }
    }
    if (!ok) return;
    for (int j : jumps) prog[j].x = (int16_t)pc();
  }

  void seq(const Seq &s) {
    for (size_t i = 0; ok && i < s.size(); i++) rep(s[i]);
  }

  void one(const Node &n) {
    switch (n.kind) {
      case Node::Char: emit(Insn::Char, n.c); break;
      case Node::Any: emit(Insn::Any); break;
      case Node::Class: emit(Insn::Class, 0, n.cls); break;
      case Node::Start: emit(Insn::Bol); break;
      case Node::End: emit(Insn::Eol); break;
      case Node::Group: alts(n.alts); break;
    }
  }

  void rep(const Node &n) {
    for (int i = 0; ok && i < n.min; i++) one(n);   // mandatory copies
    if (!ok) return;
    if (n.max < 0) {   // L: split body, end; body; jmp L; end:
      const int sp = emit(Insn::Split);
      if (!ok) return;
      prog[sp].x = (int16_t)pc();
      one(n);
      emit(Insn::Jmp, 0, sp);
      if (!ok) return;
      prog[sp].y = (int16_t)pc();
      return;
    }
    // optional copies: split body, end; body; split body2, end; body2; ... end:
    std::vector<int> splits;
    for (int i = n.min; ok && i < n.max; i++) {
      const int sp = emit(Insn::Split);
      if (!ok) return;
      prog[sp].x = (int16_t)pc();
      splits.push_back(sp);
      one(n);
    }
    if (!ok) return;
    for (int sp : splits) prog[sp].y = (int16_t)pc();
  }
};

struct Program {
  std::vector<Insn> prog;
  std::vector<CharClass> classes;
};

bool compile(const char *pattern, Program &out) {
  if (!pattern) return false;
  Parser ps(pattern);
  const std::vector<Seq> alts = ps.alternatives();
  if (!ps.ok || *ps.p != 0) return false;
  Compiler c;
  c.alts(alts);
  c.emit(Insn::Match);
  if (!c.ok) return false;
  out.prog = std::move(c.prog);
  out.classes = std::move(ps.classes);
  return true;
}

// ------------------------------------------------------------------ simulation
struct Sim {
  const Program &p;
  size_t len;
  std::vector<int> mark;   // generation stamp per pc, so a state enters a list once per step
  std::vector<int> work;   // explicit epsilon-closure stack
  int gen = 0;

  Sim(const Program &prog, size_t n) : p(prog), len(n), mark(prog.prog.size(), -1) { work.reserve(prog.prog.size()); }

  // Adds pc and its epsilon closure at input position pos to `list`. Returns true if Match is reachable.
  bool add(std::vector<int> &list, int start, size_t pos) {
    work.clear();
    work.push_back(start);
    while (!work.empty()) {
      const int pc = work.back();
      work.pop_back();
      if (mark[pc] == gen) continue;
      mark[pc] = gen;
      const Insn &in = p.prog[pc];
      switch (in.op) {
        case Insn::Jmp: work.push_back(in.x); break;
        case Insn::Split:
          work.push_back(in.y);
          work.push_back(in.x);
          break;
        case Insn::Bol:
          if (pos == 0) work.push_back(pc + 1);
          break;
        case Insn::Eol:
          if (pos == len) work.push_back(pc + 1);
          break;
        case Insn::Match: return true;
        default: list.push_back(pc); break;   // consuming state
      }
    }
    return false;
  }

  bool run(const char *s) {
    std::vector<int> clist, nlist;
    clist.reserve(p.prog.size());
    nlist.reserve(p.prog.size());
    for (size_t pos = 0;; pos++) {
      // Unanchored search: a fresh thread may start at every position (same as JS test()).
      if (add(clist, 0, pos)) return true;
      if (pos == len) return false;
      gen++;
      nlist.clear();
      const char ch = s[pos];
      for (int pc : clist) {
        const Insn &in = p.prog[pc];
        bool step = false;
        switch (in.op) {
          case Insn::Char: step = ch == in.c; break;
          case Insn::Any: step = ch != '\n'; break;
          case Insn::Class: step = p.classes[in.x].has(ch); break;
          default: break;
        }
        if (step && add(nlist, pc + 1, pos + 1)) return true;
      }
      clist.swap(nlist);
      // `gen` stays the same so the fresh start thread added at the top of the loop merges into this list.
    }
  }
};

}  // namespace

bool minireValid(const char *pattern) {
  Program p;
  return compile(pattern, p);
}

bool minireMatch(const char *pattern, const char *s) {
  Program p;
  if (!compile(pattern, p)) return true;
  if (!s) s = "";
  Sim sim(p, strlen(s));
  return sim.run(s);
}
