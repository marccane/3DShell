#ifndef _3D_SHELL_ARCHIVE_HELPER_H
#define _3D_SHELL_ARCHIVE_HELPER_H

#include <string>
#include <vector>

namespace ArchiveHelper {
    int Extract(const std::string &path);
    int ExtractGzip(const std::string &path);
    int Compress(const std::string &path);
    int CompressZip(const std::vector<std::string> &paths, const std::string &dest_path);
}

#endif
