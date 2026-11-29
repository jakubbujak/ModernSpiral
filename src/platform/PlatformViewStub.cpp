// Platforms without a native view implementation yet (macOS / Linux): the plugin runs
// (bit-exact pass-through) and reports no editor.
#if ! defined(_WIN32)
#include "PlatformView.h"

namespace ms
{
std::unique_ptr<PlatformView> PlatformView::create (void*, SpiralCore&, ViewHost&, int, int, float)
{
    return nullptr;
}
} // namespace ms
#endif
