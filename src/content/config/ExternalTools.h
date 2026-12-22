#ifndef EXTERNALTOOLS_H
#define EXTERNALTOOLS_H

#include <string>

namespace slope {

// The programs slope runs, found when first used.
enum class Tool { PdfLatex, Magick, Ghostscript, FFmpeg, FFprobe };

// Looked for in SLOPE_<TOOL>, the build path, PATH, then the usual install folders. Else the plain name is used, after one error.
const std::string& toolPath(Tool tool);

} // namespace slope

#endif // EXTERNALTOOLS_H
