// SPDX-License-Identifier: GPL-3.0-only
// Ndless additional permission: ../THIRD_PARTY_NOTICES.md
#pragma once

#include <os.h>
#include <ndialog.h>
#include <strings.h>
#include "input.h"

namespace nremote {

inline bool selectDocument(char *path, size_t capacity, Input &input)
{
    constexpr char root[] = "/documents";
    constexpr int pageSize = 4;
    if (!path || capacity < sizeof(root))
        return false;

    struct Listing {
        char **items = nullptr;
        int count = 0;
        size_t slots = 0;

        ~Listing()
        {
            for (int i = 0; i < count; ++i)
                free(items[i]);
            free(items);
        }

        bool add(const char *label, size_t bytes)
        {
            if (size_t(count) == slots) {
                if (slots > SIZE_MAX / (2 * sizeof(char *)))
                    return false;
                slots = slots ? slots * 2 : 16;
                auto **next = static_cast<char **>(realloc(items, slots * sizeof(char *)));
                if (!next)
                    return false;
                items = next;
            }
            items[count] = static_cast<char *>(malloc(bytes));
            if (!items[count])
                return false;
            memcpy(items[count++], label, bytes);
            return true;
        }
    };

    strcpy(path, root);
    for (;;) {
        const size_t length = strlen(path);
        NUC_DIR *dir = nuc_opendir(path);
        if (!dir)
            return false;
        Listing list;
        while (auto *entry = nuc_readdir(dir)) {
            const char *name = entry->d_name;
            const size_t size = strlen(name);
            if (!strcmp(name, ".") || !strcmp(name, "..") || length + size + 2 > capacity)
                continue;
            path[length] = '/';
            char *file = path + length + 1;
            memcpy(file, name, size + 1);
            struct nuc_stat st;
            if (nuc_stat(path, &st))
                continue;
            const bool folder = S_ISDIR(st.st_mode);
            if (!folder) {
                if (size <= 4 || strcasecmp(file + size - 4, ".tns"))
                    continue;
                file[size - 4] = 0;
                const char *ext = strrchr(file, '.');
                if (ext) {
                    static const char *const data[] = {
                        ".gb", ".gbc", ".gba", ".nes", ".sfc", ".smc", ".rom",
                        ".sav", ".srm", ".state", ".svs0", ".cfg", ".log", ".txt", ".report"
                    };
                    bool skip = false;
                    for (const char *suffix : data) {
                        if (!strcasecmp(ext, suffix)) {
                            skip = true;
                            break;
                        }
                    }
                    if (skip)
                        continue;
                }
                file[size - 4] = '.';
            }
            if (!list.add(folder ? file - 1 : file, size + (folder ? 2 : 1))) {
                nuc_closedir(dir);
                path[length] = 0;
                return false;
            }
        }
        nuc_closedir(dir);
        path[length] = 0;
        if (list.count) {
            qsort(list.items, list.count, sizeof(char *), [](const void *left, const void *right) {
                const char *a = *static_cast<char *const *>(left);
                const char *b = *static_cast<char *const *>(right);
                if ((a[0] == '/') != (b[0] == '/'))
                    return a[0] == '/' ? -1 : 1;
                return strcasecmp(a, b);
            });
        } else {
            show_msgbox("nRemote II", "No programs here.");
        }

        int start = 0;
        while (list.count) {
            const char *folder = strrchr(path, '/');
            char title[48];
            snprintf(title, sizeof(title), "%d/%d  %.16s%s", start / pageSize + 1,
                     (list.count + pageSize - 1) / pageSize, folder, strlen(folder) > 16 ? "..." : "");
            const char *options[pageSize + 2];
            char labels[pageSize][23];
            int rows = 0;
            while (rows < pageSize && start + rows < list.count) {
                const char *item = list.items[start + rows];
                const size_t size = strlen(item);
                if (size >= sizeof(labels[rows])) {
                    snprintf(labels[rows], sizeof(labels[rows]), "%.11s...%s", item, item + size - 8);
                    item = labels[rows];
                }
                options[rows++] = item;
            }
            const int visible = rows;
            if (start + visible < list.count)
                options[rows++] = "Next page >";
            const int previous = rows;
            if (start)
                options[rows++] = "< Previous page";

            auto *dialog = ndlg_create(title);
            if (!dialog)
                return false;
            ndlg_set_padding(dialog, 0, 4);
            ndlg_set_button_bar(dialog, NDLG_BTN_CLOSE);
            struct Choice {
                Input *input;
                int *selected;
                int index;
            } choices[pageSize + 2];
            int selected = -1;
            auto choose = [](void *data) {
                auto &choice = *static_cast<Choice *>(data);
                *choice.selected = choice.index;
                choice.input->tapEscape();
            };
            bool ok = true;
            for (int i = 0; ok && i < rows; ++i) {
                choices[i] = {&input, &selected, i};
                if (i == visible)
                    ok = ndlg_begin_group(dialog, DLG_LAYOUT_FLOW_H) == 0;
                if (ok)
                    ok = ndlg_add_button(dialog, options[i], choose, &choices[i]) == 0;
            }
            if (ok && rows > visible)
                ok = ndlg_end_group(dialog) == 0;
            if (ok)
                ok = ndlg_show(dialog) != NDLG_RESULT_ERROR;
            ndlg_destroy(dialog);
            if (!ok)
                return false;
            if (selected < 0)
                break;
            if (selected >= visible) {
                start += selected == previous ? -pageSize : pageSize;
                continue;
            }
            const char *item = list.items[start + selected];
            if (item != options[selected] && show_msgbox_2b("Open?", item, "Open", "Back") != 1)
                continue;
            if (item[0] == '/') {
                strcpy(path + length, item);
                break;
            }
            path[length] = '/';
            strcpy(path + length + 1, item);
            return true;
        }
        if (!path[length]) {
            if (length == sizeof(root) - 1)
                return false;
            *strrchr(path, '/') = 0;
        }
    }
}

} // namespace nremote
