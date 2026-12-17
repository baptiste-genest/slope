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

    return failures ? 1 : 0;
}
