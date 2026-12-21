#ifndef EXTERNALTOOLS_H
#define EXTERNALTOOLS_H

#include <string>

namespace slope {

// The programs slope runs, found when first used.
enum class Tool { PdfLatex, Magick, Ghostscript, FFmpeg, FFprobe };

// From SLOPE_<TOOL>, the build's path, PATH or the usual install folders, else its bare name after one error.
const std::string& toolPath(Tool tool);

} // namespace slope

#endif // EXTERNALTOOLS_H
