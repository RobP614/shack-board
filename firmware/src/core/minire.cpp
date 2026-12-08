#include "minire.h"

#include <functional>
#include <string>
#include <vector>

namespace {

struct Node;
using Seq = std::vector<Node>;

struct Node {
  enum Kind { Char, Any, Class, Group, Start, End } kind = Char;
  char c = 0;
  std::string cls;   // Class: pairs of (lo, hi)
  bool neg = false;
  std::vector<Seq> alts;   // Group
  int min = 1, max = 1;    // max -1 = unbounded
};

struct Parser {
  const char *p;
  bool ok = true;

  bool parseInt(int &out) {
    if (*p < '0' || *p > '9') return false;
    out = 0;
    while (*p >= '0' && *p <= '9') out = out * 10 + (*p++ - '0');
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
      alts.back().push_back(n);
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
        n.kind = Node::Group;
        if (p[0] == '?' && p[1] == ':') p += 2;   // non-capturing group: same thing here
        n.alts = alternatives();
        if (*p != ')') return false;
        p++;
        return ok;
      case '[': {
        n.kind = Node::Class;
        if (*p == '^') {
          n.neg = true;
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
          n.cls += lo;
          n.cls += hi;
        }
        if (*p != ']') return false;
        p++;
        return true;
      }
      case '\\':
        if (!*p) return false;
        n.kind = Node::Char;
        n.c = *p++;
        if (n.c == 'd') {   // \d
          n.kind = Node::Class;
          n.cls = "09";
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

struct Matcher {
  const char *s;
  size_t len;
  using K = std::function<bool(size_t)>;

  bool one(const Node &n, size_t pos, const K &k) const {
    switch (n.kind) {
      case Node::Start: return pos == 0 && k(pos);
      case Node::End: return pos == len && k(pos);
      case Node::Any: return pos < len && s[pos] != '\n' && k(pos + 1);
      case Node::Char: return pos < len && s[pos] == n.c && k(pos + 1);
      case Node::Class: {
        if (pos >= len) return false;
        bool in = false;
        for (size_t i = 0; i + 1 < n.cls.size(); i += 2)
          if (s[pos] >= n.cls[i] && s[pos] <= n.cls[i + 1]) in = true;
        return in != n.neg && k(pos + 1);
      }
      case Node::Group:
        for (const Seq &alt : n.alts)
          if (seq(alt, 0, pos, k)) return true;
        return false;
    }
    return false;
  }

  bool rep(const Node &n, int count, size_t pos, const K &k) const {   // greedy with backtracking
    if (n.max < 0 || count < n.max) {
      if (one(n, pos, [&](size_t p) { return (p == pos && count >= n.min) ? false : rep(n, count + 1, p, k); }))
        return true;
    }
    return count >= n.min && k(pos);
  }

  bool seq(const Seq &q, size_t i, size_t pos, const K &k) const {
    if (i == q.size()) return k(pos);
    return rep(q[i], 0, pos, [&](size_t p) { return seq(q, i + 1, p, k); });
  }
};

bool compile(const char *pattern, std::vector<Seq> &out) {
  if (!pattern) return false;
  Parser ps{pattern};
  out = ps.alternatives();
  return ps.ok && *ps.p == 0;
}

}  // namespace

bool minireValid(const char *pattern) {
  std::vector<Seq> alts;
  return compile(pattern, alts);
}

bool minireMatch(const char *pattern, const char *s) {
  std::vector<Seq> alts;
  if (!compile(pattern, alts)) return true;
  if (!s) s = "";
  Node top;
  top.kind = Node::Group;
  top.alts = alts;
  Matcher m{s, std::char_traits<char>::length(s)};
  for (size_t start = 0; start <= m.len; start++)
    if (m.one(top, start, [](size_t) { return true; })) return true;
  return false;
}
