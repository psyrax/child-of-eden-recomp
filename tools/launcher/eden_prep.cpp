// Helper for prepare.sh, so that the player's machine needs no Python. Commands:
//   eden-prep cat <image> <file>            writes one file of the disc image to stdout (path inside the disc)
//   eden-prep extract <image> <folder>      extracts the whole disc image; prints "progress 0..1" lines
//   eden-prep sort-eh-frame <elf>...        sorts .eh_frame_hdr (same job as tools/build/sort_eh_frame_hdr.py)
// Exit codes: 0 fine, 1 wrong or damaged input, 2 usage, 3 cannot write (disk full, permissions).
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;

namespace {

constexpr uint64_t kSector = 2048;
struct WriteError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Little-endian host assumed (x86_64).
template <class T>
T rd(const Bytes& b, uint64_t off) {
  if (off > b.size() || b.size() - off < sizeof(T)) throw std::runtime_error("damaged structure (out of range)");
  T v;
  std::memcpy(&v, b.data() + off, sizeof v);
  return v;
}

struct Entry {
  std::string path;
  uint64_t offset, size;
  bool dir;
};

class Image {
 public:
  explicit Image(const char* path) : f_(path, std::ios::binary) {
    if (!f_) throw std::runtime_error("the file cannot be opened");
    f_.seekg(0, std::ios::end);
    size_ = uint64_t(f_.tellg());
    for (uint64_t base : {uint64_t(0), 0xFB20 * kSector, 0x20600 * kSector, uint64_t(0x0FD90000), uint64_t(0x02080000),
                          uint64_t(0x18300000)}) {
      if (base + 33 * kSector > size_) continue;
      const Bytes d = read(base + 32 * kSector, kSector);
      if (std::memcmp(d.data(), "MICROSOFT*XBOX*MEDIA", 20) != 0) continue;
      base_ = base;
      walk(rd<uint32_t>(d, 20), rd<uint32_t>(d, 24), "", 0);
      return;
    }
    throw std::runtime_error("it is not an Xbox 360 disc");
  }

  Bytes read(uint64_t off, uint64_t n) {
    if (off > size_ || size_ - off < n) throw std::runtime_error("the disc image is cut short");
    Bytes b(n);
    f_.clear();
    f_.seekg(std::streamoff(off));
    if (n && !f_.read(reinterpret_cast<char*>(b.data()), std::streamsize(n)))
      throw std::runtime_error("the disc image cannot be read");
    return b;
  }

  const std::vector<Entry>& entries() const { return entries_; }

 private:
  void walk(uint32_t sector, uint32_t size, const std::string& prefix, int depth) {
    if (depth > 32 || size > (64u << 20)) throw std::runtime_error("the disc image is damaged (folder table)");
    const Bytes t = read(base_ + sector * kSector, size);
    std::set<uint32_t> seen;
    std::vector<uint32_t> todo{0};
    while (!todo.empty()) {
      const uint32_t node = todo.back();
      todo.pop_back();
      const uint64_t o = uint64_t(node) * 4;
      if (o + 14 > t.size() || !seen.insert(node).second) continue;
      const auto l = rd<uint16_t>(t, o), r = rd<uint16_t>(t, o + 2);
      const auto sec = rd<uint32_t>(t, o + 4), sz = rd<uint32_t>(t, o + 8);
      if (l == 0xFFFF && r == 0xFFFF && sec == 0xFFFFFFFF) continue;
      const uint8_t attr = t[o + 12], nl = t[o + 13];
      if (o + 14 + nl > t.size()) throw std::runtime_error("the disc image is damaged (file name)");
      const std::string name(reinterpret_cast<const char*>(t.data() + o + 14), nl);
      if (name.empty() || name == "." || name == ".." || name.find_first_of(std::string("/\\\0", 3)) != std::string::npos)
        throw std::runtime_error("the disc image is damaged (unsafe file name)");
      const bool dir = attr & 0x10;
      entries_.push_back({prefix + name, base_ + sec * kSector, sz, dir});
      if (dir && sz) walk(sec, sz, prefix + name + "/", depth + 1);
      todo.push_back(l);
      todo.push_back(r);
    }
  }

  std::ifstream f_;
  uint64_t size_ = 0, base_ = 0;
  std::vector<Entry> entries_;
};

template <class Sink>
void copy(Image& img, const Entry& e, Sink sink) {
  for (uint64_t done = 0; done < e.size;) {
    const uint64_t n = std::min<uint64_t>(e.size - done, 4u << 20);
    sink(img.read(e.offset + done, n));
    done += n;
  }
}

int cmd_cat(const char* iso, const std::string& name) {
  Image img(iso);
  for (const Entry& e : img.entries()) {
    if (e.dir || e.path != name) continue;
    copy(img, e, [](const Bytes& b) {
      if (std::fwrite(b.data(), 1, b.size(), stdout) != b.size()) throw WriteError("cannot write");
    });
    if (std::fflush(stdout)) throw WriteError("cannot write");
    return 0;
  }
  throw std::runtime_error("the disc has no " + name);
}

int cmd_extract(const char* iso, const fs::path& out) {
  Image img(iso);
  uint64_t total = 1, done = 0, files = 0;
  int shown = -1;
  for (const Entry& e : img.entries())
    if (!e.dir) total += e.size;
  fs::create_directories(out);
  for (const Entry& e : img.entries()) {
    const fs::path p = out / e.path;
    if (e.dir) {
      fs::create_directories(p);
      continue;
    }
    fs::create_directories(p.parent_path());
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    if (!o) throw WriteError("cannot create " + p.string());
    copy(img, e, [&](const Bytes& b) {
      if (!o.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size())))
        throw WriteError("cannot write " + p.string() + " (is the disk full?)");
      done += b.size();
      if (const int pc = int(done * 100 / total); pc != shown) {
        shown = pc;
        std::printf("progress %.2f\n", pc / 100.0);
        std::fflush(stdout);
      }
    });
    o.close();
    if (!o) throw WriteError("cannot write " + p.string() + " (is the disk full?)");
    ++files;
  }
  std::fprintf(stderr, "%llu files, %llu bytes\n", (unsigned long long)files, (unsigned long long)done);
  return 0;
}

// With -mcmodel=large, LLD 21 leaves the .eh_frame_hdr search table unsorted and every C++ throw ends in
// std::terminate (see tools/build/sort_eh_frame_hdr.py).
void sort_eh_frame(const char* path) {
  Bytes d;
  {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error(std::string("cannot open ") + path);
    d.assign(std::istreambuf_iterator<char>(f), {});
  }
  if (d.size() < 64 || std::memcmp(d.data(), "\x7f" "ELF\2\1", 6) != 0)
    throw std::runtime_error(std::string(path) + ": not a little-endian ELF64");
  const uint64_t sh = rd<uint64_t>(d, 0x28);
  const uint16_t es = rd<uint16_t>(d, 0x3A), n = rd<uint16_t>(d, 0x3C), sx = rd<uint16_t>(d, 0x3E);
  const uint64_t names = rd<uint64_t>(d, sh + uint64_t(sx) * es + 0x18);
  static const char kWant[] = ".eh_frame_hdr";
  for (unsigned i = 0; i < n; ++i) {
    const uint64_t s = sh + uint64_t(i) * es, nm = names + rd<uint32_t>(d, s);
    if (nm + sizeof kWant > d.size() || std::memcmp(d.data() + nm, kWant, sizeof kWant) != 0) continue;
    const uint64_t off = rd<uint64_t>(d, s + 0x18), size = rd<uint64_t>(d, s + 0x20);
    if (rd<uint8_t>(d, off) != 1 || rd<uint8_t>(d, off + 2) != 0x03 || rd<uint8_t>(d, off + 3) != 0x3B)
      throw std::runtime_error(std::string(path) + ": unsupported .eh_frame_hdr encoding");
    const uint32_t cnt = rd<uint32_t>(d, off + 8);
    if (12 + 8ull * cnt > size || off + size > d.size())
      throw std::runtime_error(std::string(path) + ": corrupt .eh_frame_hdr");
    std::vector<std::pair<int32_t, int32_t>> t;
    t.reserve(cnt);
    for (uint32_t k = 0; k < cnt; ++k)
      t.emplace_back(rd<int32_t>(d, off + 12 + 8ull * k), rd<int32_t>(d, off + 16 + 8ull * k));
    const auto less = [](const auto& a, const auto& b) { return a.first < b.first; };
    if (std::is_sorted(t.begin(), t.end(), less)) {
      std::printf("%s: %u entries, already sorted\n", path, cnt);
      return;
    }
    std::stable_sort(t.begin(), t.end(), less);
    std::vector<int32_t> flat;
    flat.reserve(2ull * cnt);
    for (const auto& e : t) {
      flat.push_back(e.first);
      flat.push_back(e.second);
    }
    std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
    f.seekp(std::streamoff(off + 12));
    f.write(reinterpret_cast<const char*>(flat.data()), std::streamsize(flat.size() * 4));
    f.close();
    if (!f) throw WriteError(std::string(path) + ": cannot write");
    std::printf("%s: %u entries, sorted\n", path, cnt);
    return;
  }
  throw std::runtime_error(std::string(path) + ": no .eh_frame_hdr section");
}

}  // namespace

int main(int argc, char** argv) {
  const std::string cmd = argc > 1 ? argv[1] : "";
  try {
    if (cmd == "cat" && argc == 4) return cmd_cat(argv[2], argv[3]);
    if (cmd == "extract" && argc == 4) return cmd_extract(argv[2], argv[3]);
    if (cmd == "sort-eh-frame" && argc > 2) {
      for (int i = 2; i < argc; ++i) sort_eh_frame(argv[i]);
      return 0;
    }
  } catch (const WriteError& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 3;
  } catch (const fs::filesystem_error& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 3;
  } catch (const std::exception& e) {
    std::fprintf(stderr, "%s\n", e.what());
    return 1;
  }
  std::fprintf(stderr, "usage: eden-prep cat <image> <file> | extract <image> <folder> | sort-eh-frame <elf>...\n");
  return 2;
}
