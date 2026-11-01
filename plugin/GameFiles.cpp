#include "GameFiles.h"

#include "Seh.h"

#include <cstring>
#include <sstream>
#include <string_view>
#include <stdexcept>
#include <vector>

namespace UBEComp::GameFiles {
    // `binary_read` is protected in CommonLib: `read` reports only success, so the byte count comes from tell().
    bool LoadNif(const std::string& key, nifly::NifFile& nif, std::string& error) {
        RE::BSResourceNiBinaryStream stream("meshes\\" + key);
        if (!stream.good()) {
            error = "not found";
            return false;
        }
        std::string bytes;
        std::vector<char> buffer(64 * 1024);
        for (;;) {
            const auto before = stream.tell();
            stream.read(buffer.data(), static_cast<std::uint32_t>(buffer.size()));
            const auto n = stream.tell() - before;
            if (n == 0) break;  // engine notes §10.4 marks "0 at EOF" as inferred
            if (n > buffer.size() || bytes.size() + n > (16u << 20)) {
                error = "read size implausible";
                return false;
            }
            bytes.append(buffer.data(), n);
        }
        return Guarded(
            [&] {
                std::istringstream in(bytes);
                if (nif.Load(in) != 0) throw std::runtime_error("not a nif");
            },
            error);
    }

    std::optional<std::uint32_t> TriVertexCount(const std::string& key) {
        RE::BSResourceNiBinaryStream stream("meshes\\" + key);
        if (!stream.good()) return std::nullopt;
        char head[12]{};
        const auto before = stream.tell();
        stream.read(head, sizeof head);
        if (stream.tell() - before != sizeof head || std::string_view(head, 8) != "FRTRI003") return std::nullopt;
        std::uint32_t count = 0;
        std::memcpy(&count, head + 8, sizeof count);
        return count;
    }
}
