#include <archive.h>
#include <archive_entry.h>
#include <algorithm>
#include <codecvt>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <locale>
#include <string>
#include <vector>
#include <zlib.h>

#include "config.h"
#include "fs.h"
#include "gui.h"
#include "log.h"
#include "utils.h"

mode_t umask(mode_t mask) {
    return 0;
}

static void MakeDirs(const std::string &path) {
    size_t pos = path.find('/', cfg.cwd.size());
    while (pos != std::string::npos) {
        std::string dir = path.substr(0, pos);
        FSUSER_CreateDirectory(archive, fsMakePath(PATH_ASCII, dir.c_str()), 0);
        pos = path.find('/', pos + 1);
    }
}

namespace ArchiveHelper {
    u64 CountFiles(const std::string &path) {
        int ret = 0;
        u64 count = 0;

        struct archive *arch = archive_read_new();
        archive_read_support_format_all(arch);

        if ((ret = archive_read_open_filename(arch, path.c_str(), 0x3000)) != ARCHIVE_OK) {
            archive_read_close(arch);
            archive_read_free(arch);
            return ret;
        }

        struct archive_entry *entry;
        while((ret = archive_read_next_header(arch, &entry)) == ARCHIVE_OK) {
            if (ret == ARCHIVE_EOF)
                break;

            count++;
        }
        
        archive_read_close(arch);
        archive_read_free(arch);
        return count;
    }

    int Extract(const std::string &path) {
        int ret = 0;

        int flags = ARCHIVE_EXTRACT_TIME;
        flags |= ARCHIVE_EXTRACT_PERM;
        flags |= ARCHIVE_EXTRACT_ACL;
        flags |= ARCHIVE_EXTRACT_FFLAGS;

        struct archive *arch = archive_read_new();
        archive_read_support_format_all(arch);

        struct archive *ext = archive_write_disk_new();
        archive_write_disk_set_options(ext, flags);

        if ((ret = archive_read_open_filename(arch, path.c_str(), 0x3000)) != ARCHIVE_OK) {
            archive_read_close(arch);
            archive_read_free(arch);
            archive_write_close(ext);
            archive_write_free(ext);
            Log::Error("archive_read_open_filename(%s) failed: %s\n", path.c_str(), archive_error_string(arch));
            return ret;
        }

        u64 index = 0, count = ArchiveHelper::CountFiles(path);
        std::string filename = std::filesystem::path(path).filename();

        struct archive_entry *entry = nullptr;
        while((ret = archive_read_next_header(arch, &entry)) == ARCHIVE_OK) {
            if (Utils::IsCancelButtonPressed()) {
                archive_read_close(arch);
                archive_read_free(arch);
                archive_write_close(ext);
                archive_write_free(ext);
                return 0;
            }

            if (ret == ARCHIVE_EOF)
                break;
            if (ret < ARCHIVE_OK)
                Log::Error("archive_read_next_header(%s) failed: %s\n", path.c_str(), archive_error_string(arch));

            const char *entry_name = archive_entry_pathname(entry);
            std::string dest_path = cfg.cwd + entry_name;
            MakeDirs(dest_path);
            
            archive_entry_update_pathname_utf8(entry, dest_path.c_str());
            
            s64 entry_size = archive_entry_size(entry);

            if (archive_entry_filetype(entry) == AE_IFDIR) {
                FSUSER_CreateDirectory(archive, fsMakePath(PATH_ASCII, dest_path.c_str()), 0);
                GUI::ProgressBar("Extracting", filename, index, count);
                index++;
                continue;
            }

            ret = archive_write_header(ext, entry);
            if (ret < ARCHIVE_OK)
                Log::Error("archive_write_header(%s) failed: %s\n", dest_path.c_str(), archive_error_string(arch));
            else if (entry_size > 0) {
                Handle dest_handle;
                FSUSER_CreateFile(archive, fsMakePath(PATH_ASCII, dest_path.c_str()), 0, entry_size);
                
                if (R_FAILED(ret = FSUSER_OpenFile(&dest_handle, archive, fsMakePath(PATH_ASCII, dest_path.c_str()), FS_OPEN_WRITE, 0))) {
                    Log::Error("FSUSER_OpenFile(%s) failed: 0x%x\n", dest_path.c_str(), ret);
                    archive_read_close(arch);
                    archive_read_free(arch);
                    archive_write_close(ext);
                    archive_write_free(ext);
                    return ret;
                }
                
                u32 bytes_written = 0;
                const u64 buf_size = 0x10000;
                u64 offset = 0;
                u8 *buf = new u8[buf_size];
                
                do {
                    if (Utils::IsCancelButtonPressed()) {
                        FSFILE_SetSize(dest_handle, offset);
                        archive_read_close(arch);
                        archive_read_free(arch);
                        archive_write_close(ext);
                        archive_write_free(ext);
                        delete[] buf;
                        FSFILE_Close(dest_handle);
                        return 0;
                    }

                    std::memset(buf, 0, buf_size);
                    u32 bytes_read = archive_read_data(arch, buf, buf_size);
                    
                    if (R_FAILED(ret = FSFILE_Write(dest_handle, &bytes_written, offset, buf, bytes_read, FS_WRITE_FLUSH))) {
                        Log::Error("FSFILE_Write(%s) failed: 0x%x\n", dest_path.c_str(), ret);
                        archive_read_close(arch);
                        archive_read_free(arch);
                        archive_write_close(ext);
                        archive_write_free(ext);
                        delete[] buf;
                        FSFILE_Close(dest_handle);
                        return ret;
                    }
                    
                    offset += bytes_read;
                } while(offset < static_cast<u64>(entry_size));

                delete[] buf;
                FSFILE_Close(dest_handle);
            }

            GUI::ProgressBar("Extracting", filename, index, count);
            index++;
        }
        
        archive_read_close(arch);
        archive_read_free(arch);
        archive_write_close(ext);
        archive_write_free(ext);
        return 0;
    }

    int ExtractGzip(const std::string &path) {
        std::string dest_path = cfg.cwd + std::filesystem::path(path).stem().string();
        std::string filename = std::filesystem::path(path).filename();

        FILE *size_fp = std::fopen(path.c_str(), "rb");
        if (!size_fp)
            return -1;
        std::fseek(size_fp, 0, SEEK_END);
        u64 src_size = std::ftell(size_fp);
        std::fclose(size_fp);

        gzFile src = gzopen(path.c_str(), "rb");
        if (!src)
            return -1;

        FILE *dest = std::fopen(dest_path.c_str(), "wb");
        if (!dest) {
            gzclose(src);
            return -1;
        }

        const int buf_size = 0x10000;
        u8 *buf = new u8[buf_size];
        int bytes_read;

        while ((bytes_read = gzread(src, buf, buf_size)) > 0) {
            if (Utils::IsCancelButtonPressed()) {
                gzclose(src);
                std::fclose(dest);
                delete[] buf;
                std::remove(dest_path.c_str());
                return 0;
            }

            std::fwrite(buf, 1, bytes_read, dest);
            GUI::ProgressBar("Extracting", filename, gzoffset(src), src_size);
        }

        delete[] buf;
        gzclose(src);
        std::fclose(dest);
        return 0;
    }

    int Compress(const std::string &path) {
        std::string dest_path = path + ".gz";
        std::string filename = std::filesystem::path(path).filename();

        FILE *src = std::fopen(path.c_str(), "rb");
        if (!src)
            return -1;

        std::fseek(src, 0, SEEK_END);
        u64 src_size = std::ftell(src);
        std::fseek(src, 0, SEEK_SET);

        gzFile dest = gzopen(dest_path.c_str(), "wb");
        if (!dest) {
            std::fclose(src);
            return -1;
        }

        const int buf_size = 0x10000;
        u8 *buf = new u8[buf_size];
        u64 offset = 0;
        size_t bytes_read;

        while ((bytes_read = std::fread(buf, 1, buf_size, src)) > 0) {
            if (Utils::IsCancelButtonPressed()) {
                std::fclose(src);
                gzclose(dest);
                delete[] buf;
                std::remove(dest_path.c_str());
                return 0;
            }

            if (gzwrite(dest, buf, bytes_read) == 0) {
                std::fclose(src);
                gzclose(dest);
                delete[] buf;
                std::remove(dest_path.c_str());
                return -1;
            }

            offset += bytes_read;
            GUI::ProgressBar("Compressing", filename, offset, src_size);
        }

        delete[] buf;
        std::fclose(src);
        gzclose(dest);
        return 0;
    }

    struct MemBuf {
        u8 *data = nullptr;
        size_t size = 0;
        size_t cap = 0;
        bool oom = false;

        ~MemBuf() { std::free(data); }

        bool append(const void *src, size_t len) {
            if (size + len > cap) {
                size_t new_cap = std::max(cap * 2, size + len + 0x100000u);
                u8 *p = static_cast<u8 *>(std::realloc(data, new_cap));
                if (!p) { oom = true; return false; }
                data = p;
                cap = new_cap;
            }
            std::memcpy(data + size, src, len);
            size += len;
            return true;
        }
    };

    static la_ssize_t memWriteCb(struct archive *, void *ud, const void *buf, size_t len) {
        auto *mb = static_cast<MemBuf *>(ud);
        if (!mb->append(buf, len)) return -1;
        return static_cast<la_ssize_t>(len);
    }

    struct ArchiveDirEntry {
        std::string full_path;
        std::string entry_name;
        bool is_dir;
        u64 size;
    };

    static void CollectEntries(const std::string &src_path, const std::string &prefix,
                                std::vector<ArchiveDirEntry> &entries) {
        Handle dir;
        if (R_FAILED(FSUSER_OpenDirectory(&dir, archive, fsMakePath(PATH_ASCII, src_path.c_str()))))
            return;

        u32 count = 0;
        do {
            FS_DirectoryEntry e;
            if (R_FAILED(FSDIR_Read(dir, &count, 1, &e))) break;
            if (count != 1) break;

            const std::u16string name_u16 = reinterpret_cast<const char16_t *>(e.name);
            const std::string name = std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t>{}.to_bytes(name_u16.data());

            if (e.attributes & FS_ATTRIBUTE_DIRECTORY) {
                entries.push_back({src_path + name + "/", prefix + name + "/", true, 0});
                CollectEntries(src_path + name + "/", prefix + name + "/", entries);
            } else {
                entries.push_back({src_path + name, prefix + name, false, e.fileSize});
            }
        } while (count > 0);

        FSDIR_Close(dir);
    }

    static int WriteFileEntry(struct archive *a, const std::string &file_path,
                               const std::string &entry_name, const std::string &display_name,
                               u64 &progress, u64 total, u64 file_size) {
        Handle src_handle;
        if (R_FAILED(FSUSER_OpenFile(&src_handle, archive, fsMakePath(PATH_ASCII, file_path.c_str()), FS_OPEN_READ, 0)))
            return -1;

        struct archive_entry *entry = archive_entry_new();
        archive_entry_set_pathname(entry, entry_name.c_str());
        archive_entry_set_filetype(entry, AE_IFREG);
        archive_entry_set_perm(entry, 0644);
        archive_entry_set_size(entry, file_size);
        archive_entry_set_mtime(entry, std::time(nullptr), 0);
        archive_write_header(a, entry);
        archive_entry_free(entry);

        const u64 buf_size = 0x10000;
        u8 *buf = new u8[buf_size];
        u64 offset = 0;
        u32 bytes_read = 0;

        while (offset < file_size) {
            if (Utils::IsCancelButtonPressed()) {
                delete[] buf;
                FSFILE_Close(src_handle);
                return 1;
            }

            u64 to_read = std::min(buf_size, file_size - offset);
            if (R_FAILED(FSFILE_Read(src_handle, &bytes_read, offset, buf, to_read))) {
                delete[] buf;
                FSFILE_Close(src_handle);
                return -1;
            }

            archive_write_data(a, buf, bytes_read);
            offset += bytes_read;
            progress += bytes_read;
            GUI::ProgressBar("Compressing", display_name, progress, total > 0 ? total : 1);
        }

        delete[] buf;
        FSFILE_Close(src_handle);
        return 0;
    }

    static void AddPathToEntries(const std::string &path, std::vector<ArchiveDirEntry> &entries) {
        std::string filename = std::filesystem::path(path).filename().string();

        Handle dir_check;
        bool is_dir = R_SUCCEEDED(FSUSER_OpenDirectory(&dir_check, archive, fsMakePath(PATH_ASCII, path.c_str())));
        if (is_dir) FSDIR_Close(dir_check);

        if (is_dir) {
            CollectEntries(path + "/", filename + "/", entries);
        } else {
            u64 size = 0;
            Handle f;
            if (R_SUCCEEDED(FSUSER_OpenFile(&f, archive, fsMakePath(PATH_ASCII, path.c_str()), FS_OPEN_READ, 0))) {
                FSFILE_GetSize(f, &size);
                FSFILE_Close(f);
            }
            entries.push_back({path, filename, false, size});
        }
    }

    int CompressZip(const std::vector<std::string> &paths, const std::string &dest_path) {
        // Check if destination already exists
        Handle check;
        bool dest_exists = R_SUCCEEDED(FSUSER_OpenFile(&check, archive, fsMakePath(PATH_ASCII, dest_path.c_str()), FS_OPEN_READ, 0));
        if (dest_exists) {
            FSFILE_Close(check);
            return -2;
        }

        // Collect all entries from every path
        std::vector<ArchiveDirEntry> entries;
        for (auto &path : paths)
            AddPathToEntries(path, entries);

        u64 total = 0;
        for (auto &e : entries)
            if (!e.is_dir) total += e.size;

        // Build archive in memory via callbacks — avoids fseek issues with 3DS newlib
        MemBuf mb;
        struct archive *a = archive_write_new();
        archive_write_set_format_zip(a);
        archive_write_set_options(a, "zip:compression=deflate:compression-level=1");
        archive_write_open(a, &mb, nullptr, memWriteCb, nullptr);

        u64 progress = 0;
        int ret = 0;

        for (auto &e : entries) {
            if (Utils::IsCancelButtonPressed()) {
                ret = 1;
                break;
            }

            if (e.is_dir) {
                struct archive_entry *ae = archive_entry_new();
                archive_entry_set_pathname(ae, e.entry_name.c_str());
                archive_entry_set_filetype(ae, AE_IFDIR);
                archive_entry_set_perm(ae, 0755);
                archive_entry_set_size(ae, 0);
                archive_entry_set_mtime(ae, std::time(nullptr), 0);
                archive_write_header(a, ae);
                archive_entry_free(ae);
            } else {
                ret = WriteFileEntry(a, e.full_path, e.entry_name, e.entry_name, progress, total, e.size);
                if (ret != 0) break;
            }
        }

        archive_write_close(a);
        archive_write_free(a);

        if (ret != 0 || mb.oom)
            return ret != 0 ? ret : -1;

        // Write the in-memory archive to SDMC via ctrulib
        FSUSER_CreateFile(archive, fsMakePath(PATH_ASCII, dest_path.c_str()), 0, mb.size);
        Handle dest_handle;
        if (R_FAILED(FSUSER_OpenFile(&dest_handle, archive, fsMakePath(PATH_ASCII, dest_path.c_str()), FS_OPEN_WRITE, 0)))
            return -1;

        const u64 chunk = 0x10000;
        u64 offset = 0;
        u32 bytes_written = 0;
        while (offset < mb.size) {
            u64 to_write = std::min(chunk, mb.size - offset);
            if (R_FAILED(FSFILE_Write(dest_handle, &bytes_written, offset, mb.data + offset, to_write, FS_WRITE_FLUSH))) {
                FSFILE_Close(dest_handle);
                FSUSER_DeleteFile(archive, fsMakePath(PATH_ASCII, dest_path.c_str()));
                return -1;
            }
            offset += bytes_written;
        }

        FSFILE_Close(dest_handle);
        return 0;
    }
}
