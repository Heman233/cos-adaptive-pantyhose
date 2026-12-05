#pragma once

#include <optional>
#include <string_view>

namespace RE {
class Actor;
}

class IBodyMorphInterface;

namespace CosAdaptive {

class SKEEIntegration {
public:
    SKEEIntegration() = default;
    SKEEIntegration(const SKEEIntegration&) = delete;
    SKEEIntegration(SKEEIntegration&&) = delete;
    auto operator=(const SKEEIntegration&) -> SKEEIntegration& = delete;
    auto operator=(SKEEIntegration&&) -> SKEEIntegration& = delete;

    static auto GetSingleton() -> SKEEIntegration&;

    void Initialize();
    [[nodiscard]] auto IsAvailable() const noexcept -> bool;

    void SetAbsolute(RE::Actor& a_actor, std::string_view a_morphName, float a_value);
    [[nodiscard]] auto GetBodyMorphValue(RE::Actor& a_actor,
                                         std::string_view a_morphName) const
        -> std::optional<float>;
    void QueueModelUpdate(RE::Actor& a_actor);

private:
    IBodyMorphInterface* m_bodyMorph = nullptr;
};

}  // namespace CosAdaptive
