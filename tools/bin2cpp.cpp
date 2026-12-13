#include <cstdint>
#include <fstream>
#include <iostream>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "Usage: bin2cpp <input_bin> <output_cpp> <symbol_name>\n";
        return 1;
    }
    std::ifstream in(argv[1], std::ios::binary);
    if (!in) {
        std::cerr << "Failed to open input: " << argv[1] << "\n";
        return 1;
    }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    std::ofstream out(argv[2], std::ios::binary | std::ios::trunc);
    if (!out) {
        std::cerr << "Failed to open output: " << argv[2] << "\n";
        return 1;
    }
    const char* sym = argv[3];
    out << "#include <cstddef>\n#include <cstdint>\n\n";
    out << "extern const uint8_t " << sym << "[] = {\n";
    static const char hex[] = "0123456789abcdef";
    std::string line;
    line.reserve(128);
    for (size_t i = 0; i < data.size(); ++i) {
        if (i % 16 == 0) {
            if (i != 0) { out << line << "\n"; line.clear(); }
            line += "  ";
        }
        uint8_t b = data[i];
        line += "0x";
        line += hex[b >> 4];
        line += hex[b & 0x0F];
        if (i + 1 < data.size()) line += ",";
    }
    if (!line.empty()) out << line << "\n";
    out << "};\n";
    out << "extern const size_t " << sym << "_SIZE = " << data.size() << ";\n";
    return 0;
}
