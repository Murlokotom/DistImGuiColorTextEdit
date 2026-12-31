#include "distimgui_colortextedit/colortextedit.hpp"

namespace ImGuiColorTextEdit
{
namespace detail
{
std::vector<DirectEditor*>& DirectEditors()
{
    static std::vector<DirectEditor*> editors;
    return editors;
}
}  // namespace detail
}  // namespace ImGuiColorTextEdit
