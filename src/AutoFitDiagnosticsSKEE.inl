/*
 * Diagnostic-only SKEE read helpers. Included by SKEEIntegration.cpp only
 * when COS_AUTO_FIT_DIAGNOSTIC_BUILD is defined.
 */

namespace CosAdaptive {

auto SKEEIntegration::GetBodyMorphVersion() const noexcept -> std::uint32_t
{
    return m_bodyMorph != nullptr ? m_bodyMorph->GetVersion() : 0;
}

auto SKEEIntegration::GetAggregateMorphValue(RE::Actor& a_actor,
                                             std::string_view a_morphName) const
    -> std::optional<float>
{
    if (m_bodyMorph == nullptr || a_morphName.empty()) {
        return std::nullopt;
    }
    try {
        const std::string morphName{a_morphName};
        const float value = m_bodyMorph->GetBodyMorphs(&a_actor, morphName.c_str());
        if (!std::isfinite(value)) {
            return std::nullopt;
        }
        return value;
    } catch (...) {
        return std::nullopt;
    }
}

auto SKEEIntegration::GetMorphKeyValues(RE::Actor& a_actor,
                                        std::string_view a_morphName) const
    -> std::vector<std::pair<std::string, float>>
{
    class Collector final : public IBodyMorphInterface::MorphKeyVisitor {
    public:
        void Visit(const char* a_key, const float a_value) override
        {
            if (a_key != nullptr && std::isfinite(a_value)) {
                values.emplace_back(a_key, a_value);
            }
        }

        std::vector<std::pair<std::string, float>> values;
    };

    if (m_bodyMorph == nullptr || a_morphName.empty()) {
        return {};
    }
    try {
        const std::string morphName{a_morphName};
        Collector collector;
        m_bodyMorph->VisitKeys(&a_actor, morphName.c_str(), collector);
        std::ranges::sort(collector.values);
        return collector.values;
    } catch (...) {
        return {};
    }
}

}  // namespace CosAdaptive
