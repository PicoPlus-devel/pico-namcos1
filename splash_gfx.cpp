// The splash screen of the graphical menu
#include "menu_gfx.h"
#if FRENS_GFX_MENU
#include "splash_picture.h"
#include "repo_code.h"

void splashPage(MenuGfx::Splash &page)
{
    static const MenuGfx::Credit credits[] = {
        {"Based on", "MAME, E. Corvi"},
        {nullptr, "A. W. Jackson, D. Haywood"},
        {nullptr, "P. Stroffolino, M. Abadia"},
        {nullptr, "N. Salmoria, A. Giles"},
        {"6809", "Nathan Woods"},
        {"YM2151", "Jarek Burczynski"},
        {"Pico port", "@frenskefrens"},
        {"HDMI driver", "fliperama86"},
        {"NES/WII controllers", "@PaintYourDragon"},
        {nullptr, "@adafruit"},
    };
    page.picture = &splashPicture;
    page.clip = &splashPictureClip;
    page.title = "NamcoS1";
    page.subtitle = "Namco System 1 games";
    page.credits = credits;
    page.creditCount = sizeof(credits) / sizeof(credits[0]);
    page.link = "github.com/PicoPlus-devel/pico-namcos1";
    page.repo = &repoCode;
}
#endif
