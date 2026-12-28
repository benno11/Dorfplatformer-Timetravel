#include "EditorSidebar.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>

int main() {
    using namespace EditorSidebar;
    for (auto dimensions : {SDL_Rect{20, 10, 260, 700}, SDL_Rect{8, 8, 200, 400}}) {
        const float scale = dimensions.h < 500 ? .68f : 1.f;
        const auto makeTab = [&](Tab t, bool selection) { return make(t, selection, dimensions.x, dimensions.y, dimensions.w, dimensions.h, scale); };
        const auto tiles = makeTab(Tab::Tiles, false);
        const auto objects = makeTab(Tab::Objects, false);
        const auto selected = makeTab(Tab::Objects, true);
        const auto view = makeTab(Tab::View, true);
        assert(tiles.tileTab.x < tiles.objectTab.x && tiles.objectTab.x < tiles.viewTab.x);
        assert(tiles.select.w == 0 && tiles.move.w == 0 && tiles.configObject.w == 0);
        assert(objects.select.w > 0 && objects.move.w > 0 && objects.layerDown.w == 0);
        assert(selected.configObject.w > 0 && selected.layerDown.w > 0 && selected.layerUp.w > 0);
        assert(view.palette.h == 0 && view.erase.w == 0 && view.move.w == 0 && view.zoomOut.w > 0 && view.levelConfig.w > 0);
        assert(tiles.rows >= 6 && objects.rows >= 6);
        assert(selected.rows < objects.rows);
        assert(objects.palette.y + objects.palette.h <= objects.select.y);
        assert(selected.palette.y + selected.palette.h <= selected.configObject.y);
        assert(objects.select.y + objects.select.h < objects.footer.y);
        assert(objects.row(objects.rows - 1).y + objects.row(objects.rows - 1).h <= objects.palette.y + objects.palette.h);
        assert(view.levelConfig.y + view.levelConfig.h <= view.footer.y);
    }
    assert(!canEdit(Tab::View) && canEdit(Tab::Tiles));
    assert(!objectTools(Tab::Tiles) && !objectTools(Tab::View) && objectTools(Tab::Objects));
    assert(!layerTools(Tab::Objects, false) && !layerTools(Tab::View, true) && layerTools(Tab::Objects, true));
    assert(next(Tab::Tiles) == Tab::Objects && next(Tab::Objects) == Tab::View && next(Tab::View) == Tab::Tiles);
    assert(scrollToItem(0, 12, 20, 6) == 7);
    assert(scrollToItem(9, 2, 20, 6) == 2);
    assert(scrollToItem(100, 19, 20, 6) == 14);
    assert(scrollToItem(5, 5, 20, 0) == 0);
    const SDL_Rect track{0, 40, 8, 320};
    auto thumb = scrollThumb(track, 20, 8, 6, 16);
    assert(thumb.h == 128 && thumb.y == 136);
    assert(scrollAt(track, thumb.h, 20, 8, thumb.y) == 6);
    assert(scrollAt(track, thumb.h, 20, 8, track.y + track.h) == 12);
    assert(scrollAt(track, thumb.h, 20, 8, -200) == 0);
}
