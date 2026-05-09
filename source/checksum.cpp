#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include <mbedtls/md5.h>

#include "checksum.h"
#include "fs.h"
#include "gui.h"

namespace Checksum {
    std::string MD5(const std::string &path) {
        Handle handle;
        if (R_FAILED(FSUSER_OpenFile(&handle, archive, fsMakePath(PATH_ASCII, path.c_str()), FS_OPEN_READ, 0)))
            return "";

        u64 size = 0;
        FSFILE_GetSize(handle, &size);

        mbedtls_md5_context ctx;
        mbedtls_md5_init(&ctx);
        mbedtls_md5_starts_ret(&ctx);

        const u64 buf_size = 0x10000;
        u8 *buf = new u8[buf_size];
        u64 offset = 0;
        u32 bytes_read = 0;
        std::string filename = std::filesystem::path(path).filename();

        while (offset < size) {
            u64 to_read = std::min(buf_size, size - offset);
            if (R_FAILED(FSFILE_Read(handle, &bytes_read, offset, buf, to_read)))
                break;
            mbedtls_md5_update_ret(&ctx, buf, bytes_read);
            offset += bytes_read;
            GUI::ProgressBar("MD5 Checksum", filename, offset, size > 0 ? size : 1);
        }

        delete[] buf;
        FSFILE_Close(handle);

        unsigned char digest[16];
        mbedtls_md5_finish_ret(&ctx, digest);
        mbedtls_md5_free(&ctx);

        char hex[33];
        for (int i = 0; i < 16; i++)
            std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
        hex[32] = '\0';
        return hex;
    }
}
