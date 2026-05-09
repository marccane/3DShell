#include <string>

#include "c2d_helper.h"
#include "colours.h"
#include "config.h"
#include "gui.h"
#include "textures.h"
#include "touch.h"

static std::string msg_title;
static std::string msg_line1;
static std::string msg_line2;

namespace GUI {
    void SetMessage(const std::string &title, const std::string &line1, const std::string &line2) {
        msg_title = title;
        msg_line1 = line1;
        msg_line2 = line2;
    }

    void DisplayMessage(void) {
        int dx = ((320 - dialog.subtex->width) / 2);
        int dy = ((240 - dialog.subtex->height) / 2);

        C2D::Image(cfg.dark_theme? dialog_dark : dialog, dx, dy);
        C2D::Text(dx + 6, dy + 6 - 3, 0.42f, cfg.dark_theme? TITLE_COLOUR_DARK : TITLE_COLOUR, msg_title.c_str());

        float w = 0.f;
        C2D::GetTextSize(0.40f, &w, nullptr, msg_line1.c_str());
        C2D::Text(((320 - w) / 2), dy + 38, 0.40f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, msg_line1.c_str());

        if (!msg_line2.empty()) {
            C2D::GetTextSize(0.40f, &w, nullptr, msg_line2.c_str());
            C2D::Text(((320 - w) / 2), dy + 54, 0.40f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, msg_line2.c_str());
        }

        float ok_w = 0.f, ok_h = 0.f;
        C2D::GetTextSize(0.42f, &ok_w, &ok_h, "OK");
        C2D::Rect((288 - ok_w) - 5, (159 - ok_h) - 5, ok_w + 10, ok_h + 10, cfg.dark_theme? SELECTOR_COLOUR_DARK : SELECTOR_COLOUR_LIGHT);
        C2D::Text(288 - ok_w, (159 - ok_h) - 3, 0.42f, cfg.dark_theme? TITLE_COLOUR_DARK : TITLE_COLOUR, "OK");
    }

    void ControlMessage(MenuItem *item, u32 *kDown) {
        if ((*kDown & KEY_A) || (*kDown & KEY_B)) {
            item->state = MENU_STATE_FILEBROWSER;
            return;
        }

        float ok_w = 0.f, ok_h = 0.f;
        C2D::GetTextSize(0.42f, &ok_w, &ok_h, "OK");
        if (Touch::Rect((288 - ok_w) - 5, (159 - ok_h) - 5,
                        ((288 - ok_w) - 5) + ok_w + 10, ((159 - ok_h) - 5) + ok_h + 10)) {
            if (*kDown & KEY_TOUCH)
                item->state = MENU_STATE_FILEBROWSER;
        }
    }
}
