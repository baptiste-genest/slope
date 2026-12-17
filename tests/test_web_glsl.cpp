// The rewriting of int literals --export_web applies to every shader.
#include "../web/include/web_glsl.h"

#include <iostream>

static int failures = 0;

static void check(const std::string& in, const std::string& want)
{
    const std::string got = webglsl::floatLiterals(in);
    if (got == want) return;
    std::cerr << "CHECK FAILED: " << in << "\n  got  " << got << "\n  want " << want << std::endl;
    failures++;
}

int main()
{
    check("float x = 2*y + 1;", "float x = 2.*y + 1.;");
    check("int n = 2;", "int n = 2;");
    check("int n; n = 3;", "int n; n = 3;");
    check("float a = v[2] + 1;", "float a = v[2] + 1.;");
    check("for (int i = 0; i < 2; i++) {", "for (int i = 0; i < 2; i++) {");
    // every parameter of a list, whatever their qualifiers
    const std::string g = "vec2 march(vec2 o, out int id, float a, inout ivec2 c, const in int n) {\n";
    check(g + "id = 1; c = 2*c; a = 2*a; a = n*3;", g + "id = 1; c = 2*c; a = 2.*a; a = n*3;");
    check("int a = 0, b[2], c; b = 1; c = 2;", "int a = 0, b[2], c; b = 1; c = 2;");

    // a call taking an int keeps its argument, the rest of the line is converted
    const std::string f = "float since(int kf) { return 0.5; }\n";
    check(f + "c = smoothstep(0,1,since(3));", f + "c = smoothstep(0.,1.,since(3));");
    check(f + "c = mix(0, since (min(3,4)), 1);", f + "c = mix(0., since (min(3,4)), 1.);");

    // float(n) is a float, the rest of the statement is converted
    check("int n; c = (1 - 2*float(n))*3;", "int n; c = (1. - 2.*float(n))*3.;");
    check("int n; c = float(n + 1)*2 + n;", "int n; c = float(n + 1)*2 + n;");
    check("int n; c = vec2(1, 2*x)*vec3(n, 1, 0).x*2;", "int n; c = vec2(1., 2.*x)*vec3(n, 1, 0).x*2.;");
    check("int n = int(vec2(1, x).y) + 1;", "int n = int(vec2(1., x).y) + 1;");
    check("float a = float(3)*v[2];", "float a = float(3.)*v[2];");

    // a name is an integer in its own function only, slope's code comes before the shader
    const std::string h = "int pick(int a, int b) { int c = 2; return a*2 + c; }\n";
    check(h + "vec3 f(vec3 c) { return c*2; }", h + "vec3 f(vec3 c) { return c*2.; }");
    check("uniform int n;\nfloat f() { return g(n, 1); }", "uniform int n;\nfloat f() { return g(n, 1); }");
    check("uniform int n;\nfloat f(float n) { return 2*n; }", "uniform int n;\nfloat f(float n) { return 2.*n; }");
    check("void f() { int x = 1; float y = p.x*2; }", "void f() { int x = 1; float y = p.x*2.; }");

    return failures ? 1 : 0;
}
