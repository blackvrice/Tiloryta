#pragma once
// 외부 포맷을 옮기며 그대로 표현하지 못한 것들. 조용히 버리지 않고 여기에 남긴다

#include <string>
#include <vector>

#include <tiloryta/core/Base.hpp>

namespace tiloryta::inline TILORYTA_ABI_NAMESPACE {

struct ImportWarning {
    std::string message;
    std::string where; // 예: "layers[2] 'Ground'"
    u64 count = 1;     // 같은 문제가 이어지면 하나로 묶는다
    friend bool operator==(const ImportWarning&, const ImportWarning&) = default;
};
struct ImportReport {
    std::vector<ImportWarning> warnings;
    void warn(std::string message, std::string where) {
        for (ImportWarning& w : warnings) {
            if (w.message == message && w.where == where) {
                ++w.count;
                return;
            }
        }
        warnings.push_back({std::move(message), std::move(where), 1});
    }
};

} // namespace tiloryta
