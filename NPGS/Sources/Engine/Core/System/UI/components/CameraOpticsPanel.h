#pragma once
#include "../ui_framework.h"
#include "../../CameraOpticsSettings.h"
#include "TechBorderPanel.h"
#include "TechButton.h"
#include "TechInteractivePanel.h"
#include "InputField.h"
#include "TechSliders.h"
#include "TechText.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <utility>
#include <vector>

_NPGS_BEGIN
_SYSTEM_BEGIN
_UI_BEGIN

class CameraOpticsPanel final : public TechBorderPanel
{
private:
    class ExposureSlider final : public ThrottleTechSlider<float>
    {
    public:
        explicit ExposureSlider(float& exposure)
            : ThrottleTechSlider<float>("i18ntext.ui.camera_optics.exposure", &exposure) {}

        void SetValueFromParsedInput(double value) override
        {
            if (!std::isfinite(value)) return;
            *m_target_value = static_cast<float>(std::clamp(
                value, FCameraOpticsSettings::kMinExposure, FCameraOpticsSettings::kMaxExposure));
        }

    protected:
        void ApplyThrottle(double step) override
        {
            // Integrate in log space so the drag rate is independent of the
            // current exposure. A positive floor keeps the control reversible.
            double log_exposure = std::clamp(std::log(double(*m_target_value)) + step,
                                             -kExposureLogLimit, kExposureLogLimit);
            *m_target_value = static_cast<float>(std::exp(log_exposure));
        }

    private:
        static constexpr double kExposureLogLimit =
            FCameraOpticsSettings::kExposureExponentLimit * std::numbers::ln2_v<double>;
    };

    static constexpr float kInsetX = 8.0f;
    static constexpr float kInsetY = 6.0f;

public:
    CameraOpticsPanel(FCameraOpticsSettings& optics, float& fov, float& camera_smoothing)
        : m_requested_output(optics.RequestedOutput)
    {
        m_width = Length::Stretch();
        m_height = Length::Content();
        m_bg_color = StyleColor(ImVec4(0.0f, 0.0f, 0.0f, 0.45f));
        m_use_glass_effect = false;
        m_thickness = 1.0f;

        m_root_layout = std::make_shared<VBox>();
        m_root_layout->m_width = Length::Stretch();
        m_root_layout->m_height = Length::Content();
        m_root_layout->m_padding = 4.0f;
        m_root_layout->m_block_input = false;
        AddChild(m_root_layout);

        m_header = std::make_shared<TechInteractivePanel>();
        m_header->SetName("header");
        m_header->m_width = Length::Stretch();
        m_header->m_height = Length::Fixed(26.0f);
        m_header->m_padding = 0.0f;
        m_header->on_click = [this]() { SetExpanded(!m_expanded); };
        m_root_layout->AddChild(m_header);

        auto header_row = std::make_shared<HBox>();
        header_row->m_width = Length::Stretch();
        header_row->m_height = Length::Stretch();
        header_row->m_padding = 6.0f;
        header_row->m_block_input = false;

        m_arrow = std::make_shared<TechText>("[+]", ThemeColorID::Accent);
        m_arrow->m_width = Length::Fixed(20.0f);
        m_arrow->m_height = Length::Content();
        m_arrow->m_align_v = Alignment::Center;
        m_arrow->m_block_input = false;
        header_row->AddChild(m_arrow);

        auto title = std::make_shared<TechText>("i18ntext.ui.camera_optics.title", ThemeColorID::TextHighlight);
        title->SetName("title");
        title->m_font = UIContext::Get().m_font_bold;
        title->m_width = Length::Stretch(1.0f);
        title->m_height = Length::Content();
        title->m_align_v = Alignment::Center;
        title->m_block_input = false;
        header_row->AddChild(title);
        m_header->AddChild(header_row);

        m_content = std::make_shared<VBox>();
        m_content->SetName("content");
        m_content->m_width = Length::Stretch();
        m_content->m_height = Length::Content();
        m_content->m_padding = 4.0f;
        m_root_layout->AddChild(m_content);

        auto exposure_slider = std::make_shared<ExposureSlider>(optics.Exposure);
        exposure_slider->SetName("exposure");
        exposure_slider->SetTooltip("i18ntext.tooltip.camera_optics_exposure");
        m_content->AddChild(exposure_slider);

        auto bloom_slider = std::make_shared<LinearTechSlider<float>>(
            "i18ntext.ui.camera_optics.bloom", &optics.BloomMultiplier,
            FCameraOpticsSettings::kMinBloomMultiplier, FCameraOpticsSettings::kMaxBloomMultiplier);
        bloom_slider->SetName("bloom");
        bloom_slider->SetTooltip("i18ntext.tooltip.camera_optics_bloom");
        m_content->AddChild(bloom_slider);

        auto mode_row = std::make_shared<HBox>();
        mode_row->m_width = Length::Stretch();
        mode_row->m_height = Length::Fixed(24.0f);
        mode_row->m_padding = 8.0f;
        m_content->AddChild(mode_row);

        auto mode_label = std::make_shared<TechText>("i18ntext.ui.camera_optics.output", ThemeColorID::Text);
        mode_label->m_width = Length::Fixed(100.0f);
        mode_label->m_height = Length::Content();
        mode_label->m_align_v = Alignment::Center;
        mode_label->m_block_input = false;
        mode_row->AddChild(mode_label);

        const auto add_output = [&](bool available, EDisplayOutput output, const char* name, const char* label)
        {
            if (!available) return;
            auto button = std::make_shared<TechButton>(label, TechButton::Style::Tab);
            button->SetName(name);
            button->m_width = Length::Stretch(1.0f);
            button->m_height = Length::Stretch();
            button->SetFont(UIContext::Get().m_font_small);
            button->SetSelected(output == m_requested_output);
            button->on_click = [this, output]()
            {
                m_requested_output = output;
                for (const auto& [mode, candidate] : m_output_buttons)
                    candidate->SetSelected(mode == output);
            };
            mode_row->AddChild(button);
            m_output_buttons.emplace_back(output, button.get());
        };
        add_output(optics.SdrAvailable, EDisplayOutput::kSdr, "sdrButton", "SDR");
        add_output(optics.ScRgbAvailable, EDisplayOutput::kScRgb, "scRgbButton", "scRGB");
        add_output(optics.Hdr10Available, EDisplayOutput::kHdr10, "hdr10Button", "HDR10");

        auto fov_slider = std::make_shared<ThrottleTechSlider<float>>(
            "i18ntext.ui.camera_optics.fov", &fov);
        fov_slider->SetName("fov");
        m_content->AddChild(fov_slider);

        auto smoothing_slider = std::make_shared<LinearTechSlider<float>>(
            "i18ntext.ui.camera_optics.smoothing", &camera_smoothing, 0.0f, 100.0f);
        smoothing_slider->SetName("cameraSmoothing");
        m_content->AddChild(smoothing_slider);

        m_expanded = false;
        m_content->m_visible = false;
        m_arrow->SetSourceText("[+]");
        mode_row->m_visible = !m_output_buttons.empty();
    }

    ImVec2 Measure(ImVec2 available_size) override
    {
        if (!m_visible)
        {
            m_desired_size = { 0.0f, 0.0f };
            return m_desired_size;
        }

        const ImVec2 layout_size = m_root_layout->Measure(available_size);
        m_desired_size = { layout_size.x + kInsetX * 2.0f, layout_size.y + kInsetY * 2.0f };
        return m_desired_size;
    }

    void Arrange(const Rect& final_rect) override
    {
        TechBorderPanel::Arrange(final_rect);
        if (!m_visible) return;

        const float inner_w = std::max(0.0f, m_rect.w - kInsetX * 2.0f);
        const float inner_h = std::max(0.0f, m_rect.h - kInsetY * 2.0f);
        m_root_layout->Arrange({ kInsetX, kInsetY, inner_w, inner_h });
    }

private:
    void SetExpanded(bool expanded)
    {
        if (m_expanded == expanded) return;
        if (!expanded) CommitAndClearInteractionIn(*m_content);

        m_expanded = expanded;
        m_content->m_visible = expanded;
        m_arrow->SetSourceText(expanded ? "[-]" : "[+]");
    }

    EDisplayOutput& m_requested_output;
    bool m_expanded = false;

    std::shared_ptr<VBox> m_root_layout;
    std::shared_ptr<TechInteractivePanel> m_header;
    std::shared_ptr<TechText> m_arrow;
    std::shared_ptr<VBox> m_content;
    std::vector<std::pair<EDisplayOutput, TechButton*>> m_output_buttons; // Owned by the mode row.
};

_UI_END
_SYSTEM_END
_NPGS_END
