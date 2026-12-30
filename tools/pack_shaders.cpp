#include <windows.h>
#include <compressapi.h>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

struct Entry
{
    std::string name;
    uint32_t offset;
    uint32_t size;
};

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "Usage: pack_shaders <out_header.h> <name=path.cso> ...\n");
        return 1;
    }

    const std::string outPath = argv[1];
    std::vector<uint8_t> raw;
    std::vector<Entry> entries;

    for (int i = 2; i < argc; ++i)
    {
        std::string arg = argv[i];
        size_t eq = arg.find('=');
        if (eq == std::string::npos)
        {
            std::fprintf(stderr, "Invalid arg (expected name=path): %s\n", argv[i]);
            return 1;
        }
        std::string name = arg.substr(0, eq);
        std::string path = arg.substr(eq + 1);

        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f)
        {
            std::fprintf(stderr, "Failed to open shader binary: %s\n", path.c_str());
            return 1;
        }
        std::streamsize sz = f.tellg();
        f.seekg(0, std::ios::beg);

        Entry e{ name, static_cast<uint32_t>(raw.size()), static_cast<uint32_t>(sz) };
        size_t oldSz = raw.size();
        raw.resize(oldSz + static_cast<size_t>(sz));
        if (!f.read(reinterpret_cast<char*>(raw.data() + oldSz), sz))
        {
            std::fprintf(stderr, "Failed to read: %s\n", path.c_str());
            return 1;
        }
        entries.push_back(std::move(e));
    }

    COMPRESSOR_HANDLE comp = nullptr;
    if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &comp))
    {
        std::fprintf(stderr, "CreateCompressor(LZMS) failed: %lu\n", GetLastError());
        return 1;
    }

    SIZE_T compSize = 0;
    Compress(comp, raw.data(), raw.size(), nullptr, 0, &compSize);
    std::vector<uint8_t> compressed(compSize);
    SIZE_T finalSize = 0;
    if (!Compress(comp, raw.data(), raw.size(), compressed.data(), compressed.size(), &finalSize))
    {
        std::fprintf(stderr, "Compress(LZMS) failed: %lu\n", GetLastError());
        CloseCompressor(comp);
        return 1;
    }
    CloseCompressor(comp);
    compressed.resize(finalSize);

    std::FILE* out = std::fopen(outPath.c_str(), "wb");
    if (!out)
    {
        std::fprintf(stderr, "Failed to write: %s\n", outPath.c_str());
        return 1;
    }

    std::fprintf(out, "#pragma once\n#include <cstdint>\n\n");
    std::fprintf(out, "enum ShaderId : uint32_t\n{\n");
    for (size_t i = 0; i < entries.size(); ++i)
        std::fprintf(out, "    SHADER_%s = %zu,\n", entries[i].name.c_str(), i);
    std::fprintf(out, "    SHADER_COUNT = %zu\n};\n\n", entries.size());

    std::fprintf(out, "struct ShaderSpan { uint32_t offset; uint32_t size; };\n");
    std::fprintf(out, "static constexpr uint32_t kShaderPackRawSize = %zuu;\n", raw.size());
    std::fprintf(out, "static const ShaderSpan kShaderSpans[SHADER_COUNT] = {\n");
    for (const auto& e : entries)
        std::fprintf(out, "    { %uu, %uu }, // %s\n", e.offset, e.size, e.name.c_str());
    std::fprintf(out, "};\n\n");

    std::fprintf(out, "static const uint8_t kShaderPackData[%zu] = {\n", compressed.size());
    for (size_t i = 0; i < compressed.size(); ++i)
    {
        if (i % 16 == 0) std::fprintf(out, "    ");
        std::fprintf(out, "%u,", compressed[i]);
        if (i % 16 == 15 || i + 1 == compressed.size()) std::fprintf(out, "\n");
    }
    std::fprintf(out, "};\n");
    std::fclose(out);

    std::printf("[pack_shaders] %zu bytes -> %zu bytes LZMS (%.1f%%)\n",
        raw.size(), compressed.size(), 100.0 * compressed.size() / raw.size());
    return 0;
}
