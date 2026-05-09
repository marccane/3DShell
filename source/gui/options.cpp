#include <string>
#include <vector>

#include "archive_helper.h"
#include "c2d_helper.h"
#include "checksum.h"
#include "utf.h"
#include "colours.h"
#include "config.h"
#include "fs.h"
#include "gui.h"
#include "osk.h"
#include "textures.h"
#include "touch.h"
#include "utils.h"

static int row = 0, column = 0;
static bool copy = false, move = false, options_more = false;

namespace Options {
    static void ResetSelector(void) {
        row = 0;
        column = 0;
    }

    static void HandleMultipleCopy(MenuItem *item, Result (*func)()) {
        Result ret = 0;
        std::vector<FS_DirectoryEntry> entries;
        
        if (R_FAILED(ret = FS::GetDirList(item->checked_cwd.data(), entries)))
            return;
            
        for (u32 i = 0; i < item->checked_copy.size(); i++) {
            if (item->checked_copy.at(i)) {
                FS::Copy(&entries[i], item->checked_cwd);
                if (R_FAILED((*func)())) {
                    FS::GetDirList(cfg.cwd, item->entries);
                    GUI::ResetCheckbox(item);
                    break;
                }
            }
        }
        
        FS::GetDirList(cfg.cwd, item->entries);
        GUI::ResetCheckbox(item);
        entries.clear();
    }

    static void CreateFolder(MenuItem *item) {
        std::string path = cfg.cwd;
        std::string name = OSK::GetText("New Folder", "Enter folder name");
        path.append(name);
        std::u16string path_u16 = UTF::to_utf16(path);

        if (R_SUCCEEDED(FSUSER_CreateDirectory(archive, fsMakePath(PATH_UTF16, path_u16.c_str()), 0))) {
            FS::GetDirList(cfg.cwd, item->entries);
            GUI::ResetCheckbox(item);
        }
    }

    static void CreateFile(MenuItem *item) {
        std::string path = cfg.cwd;
        std::string name = OSK::GetText("New File", "Enter file name");
        path.append(name);
        std::u16string path_u16 = UTF::to_utf16(path);

        if (R_SUCCEEDED(FSUSER_CreateFile(archive, fsMakePath(PATH_UTF16, path_u16.c_str()), 0, 0))) {
            FS::GetDirList(cfg.cwd, item->entries);
            GUI::ResetCheckbox(item);
        }
    }

    static std::string FormatSize(u64 bytes) {
        char buf[32];
        if (bytes >= 1024ULL * 1024 * 1024)
            std::snprintf(buf, sizeof(buf), "%.2f GB", bytes / (1024.0 * 1024.0 * 1024.0));
        else if (bytes >= 1024 * 1024)
            std::snprintf(buf, sizeof(buf), "%.2f MB", bytes / (1024.0 * 1024.0));
        else if (bytes >= 1024)
            std::snprintf(buf, sizeof(buf), "%.2f KB", bytes / 1024.0);
        else
            std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
        return buf;
    }

    static void Compress(MenuItem *item) {
        std::vector<std::string> paths;
        std::string dest_path;

        bool multi = (item->checked_count > 1) && (item->checked_cwd == cfg.cwd);

        if (multi) {
            for (u32 i = 0; i < item->checked.size(); i++) {
                if (item->checked.at(i)) {
                    const std::u16string n = reinterpret_cast<const char16_t *>(item->entries[i].name);
                    paths.push_back(cfg.cwd + UTF::to_utf8(n));
                }
            }
            std::string cwd_trim = cfg.cwd.substr(0, cfg.cwd.size() - 1);
            size_t slash = cwd_trim.rfind('/');
            std::string archive_name = (slash != std::string::npos && slash + 1 < cwd_trim.size())
                ? cwd_trim.substr(slash + 1) : "archive";
            dest_path = cfg.cwd + archive_name + ".zip";
        } else {
            const std::u16string n = reinterpret_cast<const char16_t *>(item->entries[item->selected].name);
            const std::string filename = UTF::to_utf8(n);
            paths.push_back(cfg.cwd + filename);
            dest_path = cfg.cwd + filename + ".zip";
        }

        Options::ResetSelector();
        options_more = false;

        int ret = ArchiveHelper::CompressZip(paths, dest_path);

        FS::GetDirList(cfg.cwd, item->entries);
        GUI::ResetCheckbox(item);
        GUI::RecalcStorageSize(item);

        if (ret == 0) {
            Handle fh;
            u64 size = 0;
            if (R_SUCCEEDED(FSUSER_OpenFile(&fh, archive, fsMakePath(PATH_ASCII, dest_path.c_str()), FS_OPEN_READ, 0))) {
                FSFILE_GetSize(fh, &size);
                FSFILE_Close(fh);
            }
            std::string truncated = dest_path.length() > 30 ? dest_path.substr(dest_path.length() - 30) : dest_path;
            GUI::SetMessage("Archive created", truncated, "Size: " + Options::FormatSize(size));
            item->state = MENU_STATE_MESSAGE;
        } else if (ret == -2) {
            std::string zip_name = dest_path.substr(dest_path.rfind('/') + 1);
            GUI::SetMessage("Already exists", zip_name + " already exists.", "Delete it first to overwrite.");
            item->state = MENU_STATE_MESSAGE;
        } else {
            item->state = MENU_STATE_FILEBROWSER;
        }
    }

    static void ComputeChecksum(MenuItem *item, const std::string &filename) {
        if (item->entries[item->selected].attributes & FS_ATTRIBUTE_DIRECTORY)
            return;

        std::string path = cfg.cwd + filename;
        std::string md5 = Checksum::MD5(path);
        if (md5.empty()) {
            item->state = MENU_STATE_FILEBROWSER;
            return;
        }

        std::string short_name = filename.length() > 30 ? filename.substr(filename.length() - 30) : filename;
        GUI::SetMessage("MD5 Checksum", short_name, md5);
        item->state = MENU_STATE_MESSAGE;
    }

    static void Rename(MenuItem *item, const std::string &filename) {
        std::string path = OSK::GetText(filename, "Enter new name");

        if (R_SUCCEEDED(FS::Rename(&item->entries[item->selected], path.c_str()))) {
            FS::GetDirList(cfg.cwd, item->entries);
            Options::ResetSelector();
            options_more = false;
            item->state = MENU_STATE_FILEBROWSER;
        }
    }

    static void Copy(MenuItem *item) {
        if (!copy) {
            if ((item->checked_count >= 1) && (item->checked_cwd.compare(cfg.cwd) != 0))
                GUI::ResetCheckbox(item);
            if (item->checked_count <= 1)
                FS::Copy(&item->entries[item->selected], cfg.cwd);
            
            copy = !copy;
            item->state = MENU_STATE_FILEBROWSER;
        }
        else {
            if ((item->checked_count > 1) && (item->checked_cwd.compare(cfg.cwd) != 0))
                Options::HandleMultipleCopy(item, &FS::Paste);
            else {
                if (R_SUCCEEDED(FS::Paste())) {
                    FS::GetDirList(cfg.cwd, item->entries);
                    GUI::ResetCheckbox(item);
                }
            }
            
            GUI::RecalcStorageSize(item);
            copy = !copy;
            item->state = MENU_STATE_FILEBROWSER;
        }
    }

    static void Move(MenuItem *item) {
        if (!move) {
            if ((item->checked_count >= 1) && (item->checked_cwd.compare(cfg.cwd) != 0))
                GUI::ResetCheckbox(item);
                
            if (item->checked_count <= 1)
                FS::Copy(&item->entries[item->selected], cfg.cwd);
        }
        else {
            if ((item->checked_count > 1) && (item->checked_cwd.compare(cfg.cwd) != 0))
                Options::HandleMultipleCopy(item, &FS::Move);
            else if (R_SUCCEEDED(FS::Move())) {
                FS::GetDirList(cfg.cwd, item->entries);
                GUI::ResetCheckbox(item);
            }
        }
        
        move = !move;
        item->state = MENU_STATE_FILEBROWSER;
    }
}

namespace GUI {
    static float cancel_width = 0.f, cancel_height = 0.f;

    void DisplayFileOptions(MenuItem *item) {
        C2D::Image(cfg.dark_theme? options_dialog_dark : options_dialog, 54, 30);
        C2D::Text(61, 34, 0.42f, cfg.dark_theme? TITLE_COLOUR_DARK : TITLE_COLOUR, "Actions");
        
        C2D::GetTextSize(0.42f, &cancel_width, &cancel_height, "CANCEL");
        
        if (row == 0 && column == 0)
            C2D::Rect(56, 69, 103, 36, cfg.dark_theme? SELECTOR_COLOUR_DARK : SELECTOR_COLOUR_LIGHT);
        else if (row == 1 && column == 0)
            C2D::Rect(160, 69, 103, 36, cfg.dark_theme? SELECTOR_COLOUR_DARK : SELECTOR_COLOUR_LIGHT);
        else if (row == 0 && column == 1)
            C2D::Rect(56, 105, 103, 36, cfg.dark_theme? SELECTOR_COLOUR_DARK : SELECTOR_COLOUR_LIGHT);
        else if (row == 1 && column == 1)
            C2D::Rect(160, 105, 103, 36, cfg.dark_theme? SELECTOR_COLOUR_DARK : SELECTOR_COLOUR_LIGHT);
        else if (row == 0 && column == 2 && !options_more)
            C2D::Rect(56, 142, 103, 36, cfg.dark_theme? SELECTOR_COLOUR_DARK : SELECTOR_COLOUR_LIGHT);
        else if (row == 1 && column == 2 && !options_more)
            C2D::Rect(160, 142, 103, 36, cfg.dark_theme? SELECTOR_COLOUR_DARK : SELECTOR_COLOUR_LIGHT);
        else if (column == 3 && !options_more)
            C2D::Rect((256 - cancel_width) - 5, (221 - cancel_height) - 5, cancel_width+ 10, cancel_height + 10, cfg.dark_theme? SELECTOR_COLOUR_DARK : SELECTOR_COLOUR_LIGHT);
        else if (row == 0 && column == 2 && options_more)
            C2D::Rect(56, 142, 103, 36, cfg.dark_theme? SELECTOR_COLOUR_DARK : SELECTOR_COLOUR_LIGHT);
        else if (column == 3 && options_more)
            C2D::Rect((256 - cancel_width) - 5, (221 - cancel_height) - 5, cancel_width + 10, cancel_height + 10, cfg.dark_theme? SELECTOR_COLOUR_DARK : SELECTOR_COLOUR_LIGHT);
            
        C2D::Text(256 - cancel_width, 221 - cancel_height - 3, 0.42f, cfg.dark_theme? TITLE_COLOUR_DARK : TITLE_COLOUR, "CANCEL");
        
        if (!options_more) {
            C2D::Text(66, 78, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, "Properties");
            C2D::Text(66, 114, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, copy? "Paste" : "Copy");
            C2D::Text(66, 150, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, "Delete");
            C2D::Text(170, 78, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, "Refresh");
            C2D::Text(170, 114, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, move? "Paste" : "Move");
            C2D::Text(170, 150, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, "More...");
        }
        else {
            C2D::Text(66, 78, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, "New folder");
            C2D::Text(66, 114, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, "Rename");
            C2D::Text(66, 150, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, "Checksum");
            C2D::Text(170, 78, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, "New file");
            C2D::Text(170, 114, 0.42f, cfg.dark_theme? TEXT_MIN_COLOUR_DARK : TEXT_MIN_COLOUR_LIGHT, "Compress zip");
        }
    }

    void ControlFileOptions(MenuItem *item, u32 *kDown) {
        if (*kDown & KEY_RIGHT)
            row++;
        else if (*kDown & KEY_LEFT)
            row--;
        
        if (*kDown & KEY_DDOWN)
            column++;
        else if (*kDown & KEY_DUP)
            column--;

        if (!options_more) {
            Utils::SetBounds(&row, 0, 1);
            Utils::SetBounds(&column, 0, 3);
        }
        else {
            Utils::SetBounds(&column, 0, 3);
            Utils::SetBounds(&row, 0, 1);
            // Checksum is only at row 0, col 2 — clamp row when on that column
            if (column == 2 && row > 0)
                row = 0;
        }

        if (*kDown & KEY_A) {
            const std::u16string entry_name_utf16 = reinterpret_cast<const char16_t *>(item->entries[item->selected].name);
            const std::string filename = UTF::to_utf8(entry_name_utf16);

            if (row == 0) {
                if (!options_more) {
                    if (column == 0)
                        item->state = MENU_STATE_PROPERTIES;
                    else if (column == 1)
                        Options::Copy(item);
                    else if (column == 2)
                        item->state = MENU_STATE_DELETE;
                }
                else {
                    if (column == 0)
                        Options::CreateFolder(item);
                    else if (column == 1)
                        Options::Rename(item, filename);
                    else if (column == 2)
                        Options::ComputeChecksum(item, filename);
                }
            }
            else if (row == 1) {
                if (!options_more) {
                    if (column == 0) {
                        FS::GetDirList(cfg.cwd, item->entries);
                        Options::ResetSelector();
                        options_more = false;
                        item->selected = 0;
                        item->state = MENU_STATE_FILEBROWSER;
                    }
                    else if (column == 1)
                        Options::Move(item);
                    else if (column == 2) {
                        Options::ResetSelector();
                        options_more = true;
                    }
                }
                else {
                    if (column == 0)
                        Options::CreateFile(item);
                    else if (column == 1)
                        Options::Compress(item);
                }
            }
            if (column == 3) {
                copy = false;
                move = false;
                Options::ResetSelector();
                options_more = false;
                item->state = MENU_STATE_FILEBROWSER;
            }
        }
        if (*kDown & KEY_B) {
            Options::ResetSelector();

            if (!options_more)
                item->state = MENU_STATE_FILEBROWSER;
            else
                options_more = false;
        }

        if (Touch::Rect(56, 69, 159, 104)) {
            row = 0;
            column = 0;
            
            if (*kDown & KEY_TOUCH) {
                if (!options_more)
                    item->state = MENU_STATE_PROPERTIES;
                else
                    Options::CreateFolder(item);
            }
        }
        else if (Touch::Rect(160, 69, 263, 104)) {
            row = 1;
            column = 0;
            
            if (*kDown & KEY_TOUCH) {
                if (!options_more) {
                    FS::GetDirList(cfg.cwd, item->entries);
                    Options::ResetSelector();
                    options_more = false;
                    item->selected = 0;
                    item->state = MENU_STATE_FILEBROWSER;
                }
                else
                    Options::CreateFile(item);
            }
        }
        else if (Touch::Rect(56, 105, 159, 141)) {
            row = 0;
            column = 1;
            
            if (*kDown & KEY_TOUCH) {
                if (!options_more)
                    Options::Copy(item);
                else {
                    const std::u16string entry_name_utf16 = reinterpret_cast<const char16_t *>(item->entries[item->selected].name);
                    const std::string filename = UTF::to_utf8(entry_name_utf16);
                    Options::Rename(item, filename);
                }
            }
        }
        else if (Touch::Rect(160, 105, 263, 141)) {
            row = 1;
            column = 1;

            if (*kDown & KEY_TOUCH) {
                if (!options_more)
                    Options::Move(item);
                else
                    Options::Compress(item);
            }
        }
        else if (Touch::Rect(56, 142, 159, 178)) {
            row = 0;
            column = 2;

            if (*kDown & KEY_TOUCH) {
                if (!options_more)
                    item->state = MENU_STATE_DELETE;
                else {
                    const std::u16string entry_name_utf16 = reinterpret_cast<const char16_t *>(item->entries[item->selected].name);
                    const std::string filename = UTF::to_utf8(entry_name_utf16);
                    Options::ComputeChecksum(item, filename);
                }
            }
        }
        else if ((Touch::Rect(160, 142, 263, 178)) && (!options_more)) {
            row = 1;
            column = 2;
            
            if (*kDown & KEY_TOUCH) {
                Options::ResetSelector();
                options_more = true;
            }
        }
        else if (Touch::Rect((256 - cancel_width) - 5, (221 - cancel_height) - 5, ((256 - cancel_width) - 5) + cancel_width + 10, 
            ((221 - cancel_height) - 5) + cancel_height + 10)) {
            if (options_more)
                column = 2;
            else
                column = 3;
                
            if (*kDown & KEY_TOUCH) {
                Options::ResetSelector();
                options_more = false;
                copy = false;
                move = false;
                item->state = MENU_STATE_FILEBROWSER;
            }
        }
    }
}
