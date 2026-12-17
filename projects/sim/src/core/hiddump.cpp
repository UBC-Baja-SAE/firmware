#include <hidapi.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

int main(int argc, char** argv) {
    if (hid_init()) return 1;

    hid_device_info* devs = hid_enumerate(0x044f, 0);  // Thrustmaster
    std::vector<hid_device_info*> list;
    for (auto* d = devs; d; d = d->next) {
        std::printf("[%zu] %04x:%04x  %ls  usage_page=0x%x usage=0x%x\n", list.size(), d->vendor_id,
                    d->product_id, d->product_string ? d->product_string : L"?", d->usage_page, d->usage);
        list.push_back(d);
    }
    if (list.empty()) { std::printf("no Thrustmaster device found\n"); return 1; }

    const size_t idx = argc > 1 ? std::strtoul(argv[1], nullptr, 10) : 0;
    if (idx >= list.size()) return 1;
    hid_device* dev = hid_open_path(list[idx]->path);
    if (!dev) { std::printf("open failed (try System Settings > Privacy > Input Monitoring for your terminal)\n"); return 1; }
    std::printf("opened [%zu]. Hands off everything for 2 seconds to capture the baseline...\n", idx);

    using Clock = std::chrono::steady_clock;
    std::vector<uint8_t> base, lastPrinted;
    uint8_t buf[256];
    auto nextPrint = Clock::now();

    while (true) {
        const int n = hid_read_timeout(dev, buf, sizeof buf, 100);
        if (n < 0) { std::printf("read error\n"); break; }
        if (n == 0) continue;

        if (base.empty()) {
            base.assign(buf, buf + n);
            std::printf("report size: %d bytes. Now: throttle only, brake only, then wheel.\n", n);
            continue;
        }
        if (Clock::now() < nextPrint) continue;

        std::vector<uint8_t> cur(buf, buf + n);
        if (cur == lastPrinted) continue;
        nextPrint = Clock::now() + std::chrono::milliseconds(100);
        lastPrinted = cur;

        // Bytes that differ from the baseline are shown in [brackets].
        for (int i = 0; i < n; ++i)
            std::printf(cur[i] != base[i] ? "[%02x]" : " %02x ", cur[i]);
        std::printf("\n");
    }
    hid_close(dev);
    hid_exit();
    return 0;
}