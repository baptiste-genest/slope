// Rewrites desktop GLSL for WebGL2, and folds a geometry stage into the vertex stage.
#pragma once
#include <cctype>
#include <functional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace webglsl {
inline std::string sub(const std::string& s, const std::string& re, const std::string& to) {
  return std::regex_replace(s, std::regex(re), to);
}

inline std::string stripComments(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size();) {
    if (s.compare(i, 2, "//") == 0) {
      while (i < s.size() && s[i] != '\n') i++;
    } else if (s.compare(i, 2, "/*") == 0) {
      const size_t e = s.find("*/", i + 2);
      const size_t end = e == std::string::npos ? s.size() : e + 2;
      out += ' ';
      for (; i < end; i++)
        if (s[i] == '\n') out += '\n'; // the line numbers of compile errors stay right
    } else
      out += s[i++];
  }
  return out;
}

// Names declared with a type, and those after it in "int a = 0, b;".
inline std::set<std::string> declared(const std::string& s, const std::string& type) {
  std::set<std::string> names;
  const std::regex one(type + R"(\s+(\w+))"), all(type + R"(\s+\w+([^;(){}]*))"), next(R"(,\s*(\w+)\s*(?=[,=\[]|$))");
  for (std::sregex_iterator it(s.begin(), s.end(), one), e; it != e; ++it) names.insert((*it)[1]);
  for (std::sregex_iterator it(s.begin(), s.end(), all), e; it != e; ++it) {
    const std::string rest = (*it)[1];
    for (std::sregex_iterator m(rest.begin(), rest.end(), next); m != e; ++m) names.insert((*m)[1]);
  }
  return names;
}

// End of the function or of the declaration that starts at i.
inline size_t topLevelEnd(const std::string& s, size_t i) {
  for (int depth = 0; i < s.size(); i++) {
    if (s[i] == '#') i = std::min(s.find('\n', i), s.size() - 1);
    depth += (s[i] == '{') - (s[i] == '}');
    if (depth == 0 && (s[i] == ';' || s[i] == '}')) return i + 1;
  }
  return s.size();
}

// ES has no implicit int to float conversion. In a statement naming nothing of integer type, every
// integer literal is written as a float.
inline std::string floatLiterals(const std::string& in) {
  const std::string s = stripComments(in);
  const std::string type = R"(\b(?:u?int|[iu]vec[234])\b)", floating = R"(\b(?:float|vec[234])\b)";
  // a name of a function is not one in the next, slope's own code comes before the shader
  std::set<std::string> everywhere = {"int", "uint", "ivec2", "ivec3", "ivec4", "uvec2", "uvec3", "uvec4",
                                      "gl_VertexID", "layout", "textureSize", "texelFetch", "case", "switch"};
  auto isFunction = [](const std::string& t) { return std::regex_search(t.substr(0, t.find('{')), std::regex(R"(\)\s*$)")); };
  for (size_t i = 0, j; i < s.size(); i = j) {
    const std::string t = s.substr(i, (j = topLevelEnd(s, i)) - i);
    if (isFunction(t)) continue;
    for (const auto& n : declared(t, type)) everywhere.insert(n);
  }
  const std::regex intFunction(type + R"(\s+(\w+)\s*\()");
  for (std::sregex_iterator it(s.begin(), s.end(), intFunction), e; it != e; ++it) everywhere.insert((*it)[1]);
  std::set<std::string> ints;
  // functions taking one, only their arguments are left alone
  std::set<std::string> takesInt;
  const std::regex fn(R"(\b\w+\s+(\w+)\s*\(([^(){};]*)\)\s*[{;])");
  for (std::sregex_iterator it(s.begin(), s.end(), fn), e; it != e; ++it)
    if (const std::string args = (*it)[2]; std::regex_search(args, std::regex(type))) takesInt.insert((*it)[1]);

  auto isId = [](char c) { return std::isalnum((unsigned char)c) || c == '_'; };
  // the result of these is a float, so an integer in their arguments stays their business
  const std::set<std::string> toFloat = {"float", "vec2", "vec3", "vec4"};
  const std::function<std::string(const std::string&, bool)> convert = [&](const std::string& st, bool returnsInt) {
    // past the ")" of the call whose name ends at l, or 0 when it is not a call
    auto callEnd = [&](size_t l) {
      l = st.find_first_not_of(" \t\n", l);
      if (l == std::string::npos || st[l] != '(') return size_t(0);
      for (int open = 0; l < st.size();) {
        const char c = st[l++];
        open += (c == '(') - (c == ')');
        if (open == 0) return l;
      }
      return size_t(0);
    };
    bool integer = false;
    std::string same, res; // without and with the literals converted
    int bracket = 0;
    for (size_t k = 0; k < st.size();) {
      size_t l = k;
      if (std::isalpha((unsigned char)st[k]) || st[k] == '_') {
        while (l < st.size() && isId(st[l])) l++;
        const std::string id = st.substr(k, l - k);
        const bool member = k > 0 && st[k - 1] == '.'; // p.x when there is an int x
        integer |= (member ? everywhere : ints).count(id) > 0 || (id == "return" && returnsInt);
        std::string text = id;
        if (const size_t end = callEnd(l); end && toFloat.count(id)) {
          const size_t from = st.find('(', l) + 1;
          text = st.substr(k, from - k) + convert(st.substr(from, end - 1 - from), false) + ")";
          l = end;
        } else if (end && takesInt.count(id)) {
          text = st.substr(k, end - k);
          l = end;
        }
        same += text;
        res += text;
      } else if (std::isdigit((unsigned char)st[k]) ||
                 (st[k] == '.' && k + 1 < st.size() && std::isdigit((unsigned char)st[k + 1]))) {
        while (l < st.size() && (isId(st[l]) || st[l] == '.' ||
                                 ((st[l] == '-' || st[l] == '+') && (st[l - 1] == 'e' || st[l - 1] == 'E'))))
          l++;
        const std::string num = st.substr(k, l - k);
        same += num;
        res += num;
        if (bracket == 0 && num.find_first_not_of("0123456789") == std::string::npos) res += ".";
      } else {
        if (st[k] == '[') bracket++;
        if (st[k] == ']') bracket--;
        same += st[k];
        res += st[l++];
      }
      k = l;
    }
    return integer ? same : res;
  };

  const std::regex intFn("^\\s*(?:const\\s+)?" + type + R"(\s+\w+\s*\()");
  std::string out;
  int depth = 0;
  bool returnsInt = false;
  for (size_t i = 0; i < s.size();) {
    if (s[i] == '#') { // preprocessor line
      size_t j = s.find('\n', i);
      if (j == std::string::npos) j = s.size();
      out += s.substr(i, j - i);
      i = j;
      continue;
    }
    if (depth == 0) {
      const std::string t = s.substr(i, topLevelEnd(s, i) - i);
      ints = everywhere;
      if (isFunction(t)) {
        for (const auto& n : declared(t, floating)) ints.erase(n);
        for (const auto& n : declared(t, type)) ints.insert(n);
      }
    }
    size_t j = s.find_first_of(";{}#", i);
    j = j == std::string::npos ? s.size() : (s[j] == '#' ? j : j + 1);
    const std::string st = s.substr(i, j - i);
    i = j;
    if (st.back() == '{' && depth++ == 0) returnsInt = std::regex_search(st, intFn);
    if (st.back() == '}') depth--;
    out += convert(st, returnsInt);
  }
  return out;
}

inline std::string toES(std::string s) {
  s = sub(s, R"(#version[^\n]*)", "");
  s = floatLiterals(s);
  s = sub(s, R"(\bsampler1D\b)", "sampler2D");
  s = sub(s, R"(texture\(\s*t_colormap\s*,\s*(\w+)\s*\))", "texture(t_colormap, vec2($1, 0.5))");
  // a texture buffer is a 2D texture, see texBuffer in glad.h
  std::string fetch;
  const std::regex buffer(R"(\b([iu]?)samplerBuffer\s+(\w+))");
  std::set<std::string> kinds;
  const std::string before = s;
  for (std::sregex_iterator it(before.begin(), before.end(), buffer), e; it != e; ++it) {
    s = sub(s, "\\btexelFetch\\s*\\(\\s*" + (*it)[2].str() + "\\b", "bufferFetch(" + (*it)[2].str());
    if (const std::string k = (*it)[1]; kinds.insert(k).second)
      fetch += k + "vec4 bufferFetch(" + k + "sampler2D t, int i) { return texelFetch(t, ivec2(i % 2048, i / 2048), 0); }\n";
  }
  s = sub(s, R"(\b([iu]?)samplerBuffer\b)", "$1sampler2D");
  return "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\n"
         "precision highp sampler3D;\nprecision highp isampler2D;\nprecision highp usampler2D;\n" + fetch + s;
}

// Every geometry shader here reads one point and emits one strip. So each point becomes an instance,
// and vertex i of the strip runs the whole geometry stage and keeps the i-th EmitVertex().
inline std::string merge(std::string vs, std::string gs, int& stripLength) {
  std::smatch m;
  std::regex_search(gs, m, std::regex(R"(max_vertices\s*=\s*(\d+))"));
  stripLength = std::stoi(m[1]);

  vs = sub(vs, R"(#version[^\n]*)", "");
  gs = sub(gs, R"(#version[^\n]*)", "");
  gs = sub(gs, R"(layout\s*\([^)]*\)\s*(in|out)\s*;)", "");

  // outputs of the vertex stage turn into globals
  const std::regex outDecl(R"((?:\bflat\s+)?\bout\s+(\w+)\s+(\w+)\s*;)");
  std::set<std::string> vsOuts;
  for (std::sregex_iterator it(vs.begin(), vs.end(), outDecl), e; it != e; ++it) vsOuts.insert((*it)[2]);
  vs = std::regex_replace(vs, outDecl, "$1 $2;");
  for (const auto& n : vsOuts) vs = sub(vs, "\\b" + n + "\\b", "vs_" + n);
  vs = sub(vs, R"(\bgl_Position\b)", "vs_gl_Position");
  vs = sub(vs, R"(\bvoid\s+main\s*\(\s*\))", "void vs_main()");

  // inputs of the geometry stage read them
  const std::regex inDecl(R"((?:\bflat\s+)?\bin\s+(\w+)\s+(\w+)\s*\[\s*\]\s*;)");
  std::string fill;
  for (std::sregex_iterator it(gs.begin(), gs.end(), inDecl), e; it != e; ++it)
    if (vsOuts.count((*it)[2])) fill += "  " + (*it)[2].str() + "[0] = vs_" + (*it)[2].str() + ";\n";
  gs = std::regex_replace(gs, inDecl, "$1 $2[1];");
  gs = sub(gs, R"(gl_in\s*\[\s*0\s*\]\s*\.\s*gl_Position)", "vs_gl_Position");

  // outputs of the geometry stage are written to globals, latched by the chosen EmitVertex()
  std::string decls, latch;
  std::vector<std::string> outs;
  for (std::sregex_iterator it(gs.begin(), gs.end(), outDecl), e; it != e; ++it) {
    const std::string n = (*it)[2];
    decls += (*it)[0].str() + "\n";
    latch += " " + n + " = gs_" + n + ";";
    outs.push_back(n);
  }
  gs = std::regex_replace(gs, outDecl, "$1 $2;");
  for (const auto& n : outs) gs = sub(gs, "\\b" + n + "\\b", "gs_" + n);
  gs = sub(gs, R"(\bgl_Position\b)", "gs_gl_Position"); // leaves vs_gl_Position alone
  gs = sub(gs, R"(\bEndPrimitive\s*\(\s*\)\s*;)", "");
  gs = sub(gs, R"(\bvoid\s+main\s*\(\s*\))", "void gs_main()");

  // a uniform declared by both stages
  std::set<std::string> seen;
  std::string body;
  std::stringstream ss(vs + "\nint gs_count = 0;\nvec4 gs_gl_Position;\n" + decls +
                       "void EmitVertex();\n" + gs);
  for (std::string line; std::getline(ss, line);) {
    std::smatch u;
    if (std::regex_search(line, u, std::regex(R"(^\s*uniform\s+\w+\s+(\w+))")) && !seen.insert(u[1]).second) continue;
    body += line + "\n";
  }
  return "vec4 vs_gl_Position;\n" + body +
         "void EmitVertex() { if (gs_count == gl_VertexID) { gl_Position = gs_gl_Position;" + latch +
         " } gs_count++; }\n"
         "void main() {\n  gl_Position = vec4(2., 2., 2., 1.);\n  vs_main();\n" + fill + "  gs_main();\n}\n";
}
} // namespace webglsl
