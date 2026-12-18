#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

#include "Engine/Core/System/UI/ui_framework.h"
#include "Engine/Core/System/UI/components/CameraOpticsPanel.h"
#include "Engine/Core/System/UI/components/InputField.h"
#include "Engine/Core/System/UI/components/TechSliders.h"

using namespace Npgs::System::UI;

namespace
{
void Check(bool Condition, const char* Message)
{
    if (!Condition) throw std::runtime_error(Message);
}

void ResetInteraction()
{
    UIContext& Context = UIContext::Get();
    Context.ClearFocus();
    Context.ReleaseCapture();
}

void CheckCommitOnHide()
{
    ResetInteraction();
    std::string Text = "1.25";
    auto Root = std::make_shared<UIElement>();
    auto Container = std::make_shared<UIElement>();
    auto InputPtr = std::make_shared<InputField>(&Text);
    int Commits = 0;
    std::string Committed;
    bool VisibleDuringCommit = false;
    bool FocusedDuringCommit = false;
    InputPtr->on_commit = [&](const std::string& Value)
    {
        ++Commits;
        Committed = Value;
        VisibleDuringCommit = InputPtr->m_visible;
        FocusedDuringCommit = InputPtr->IsFocused();
    };
    Container->AddChild(InputPtr);
    Root->AddChild(Container);
    InputPtr->RequestFocus();
    InputPtr->CaptureMouse();
    InputPtr->SelectAll();
    InputPtr->Update(1.0f / 60.0f);
    Check(Commits == 0, "Focus must not commit before the subtree hides");
    InputPtr->m_clicked = true;
    InputPtr->m_hovered = true;

    CommitAndClearInteractionIn(*Root);
    Check(Commits == 1, "Hiding must commit focused input exactly once");
    Check(Committed == Text, "Commit must receive the current text");
    Check(VisibleDuringCommit && FocusedDuringCommit,
          "Commit must run while the owning subtree is still visible and focused");
    Check(UIContext::Get().m_focused_element == nullptr, "Focused input must lose focus");
    Check(UIContext::Get().m_captured_element == nullptr, "Capture owned by hidden subtree must be released");
    Check(!InputPtr->HasSelection(), "Commit must reset the selection");
    Check(!InputPtr->m_clicked && !InputPtr->m_hovered, "Hide must clear press and hover");

    InputPtr->m_visible = false;
    InputPtr->Update(1.0f / 60.0f);
    Check(Commits == 1, "Hidden Update must not commit the same edit again");
    ResetInteraction();
}

void CheckSubtreeBoundaries()
{
    ResetInteraction();
    {
        auto Subtree = std::make_shared<UIElement>();
        auto Focused = std::make_shared<UIElement>();
        auto Captured = std::make_shared<UIElement>();
        Subtree->AddChild(Focused);
        Subtree->AddChild(Captured);
        Focused->RequestFocus();
        Captured->CaptureMouse();

        CommitAndClearInteractionIn(*Subtree);
        Check(UIContext::Get().m_focused_element == nullptr, "Non-input focus inside subtree must be cleared");
        Check(UIContext::Get().m_captured_element == nullptr, "Capture inside subtree must be released");
    }
    ResetInteraction();
    {
        std::string Text = "3";
        auto Subtree = std::make_shared<UIElement>();
        auto InputPtr = std::make_shared<InputField>(&Text);
        auto Captured = std::make_shared<UIElement>();
        auto OutsideFocused = std::make_shared<UIElement>();
        int Commits = 0;
        InputPtr->on_commit = [&](const std::string&) { ++Commits; };
        Subtree->AddChild(InputPtr);
        Subtree->AddChild(Captured);
        OutsideFocused->RequestFocus();
        Captured->CaptureMouse();

        CommitAndClearInteractionIn(*Subtree);
        Check(Commits == 0, "Input that does not hold focus must not commit");
        Check(UIContext::Get().m_focused_element == OutsideFocused.get(),
              "Focus outside the subtree must be preserved");
        Check(UIContext::Get().m_captured_element == nullptr,
              "Capture inside the subtree must be released while focus stays outside");
    }
    ResetInteraction();
    {
        std::string Text = "4";
        auto Subtree = std::make_shared<UIElement>();
        auto InputPtr = std::make_shared<InputField>(&Text);
        auto OutsideCaptured = std::make_shared<UIElement>();
        int Commits = 0;
        InputPtr->on_commit = [&](const std::string&) { ++Commits; };
        Subtree->AddChild(InputPtr);
        InputPtr->RequestFocus();
        OutsideCaptured->CaptureMouse();
        OutsideCaptured->m_clicked = true;
        OutsideCaptured->m_hovered = true;

        CommitAndClearInteractionIn(*Subtree);
        Check(Commits == 1, "Focused input in the subtree must commit");
        Check(UIContext::Get().m_focused_element == nullptr,
              "Focused input in the subtree must lose focus");
        Check(UIContext::Get().m_captured_element == OutsideCaptured.get(),
              "Capture outside the subtree must be preserved");
        Check(OutsideCaptured->m_clicked && OutsideCaptured->m_hovered,
              "Press and hover outside the subtree must be preserved");
    }
    ResetInteraction();
}

void CheckNormalFocusLoss()
{
    ResetInteraction();
    std::string Text = "2";
    auto InputPtr = std::make_shared<InputField>(&Text);
    int Commits = 0;
    InputPtr->on_commit = [&](const std::string&) { ++Commits; };
    InputPtr->RequestFocus();
    InputPtr->Update(1.0f / 60.0f);
    Check(Commits == 0, "Focused Update must not commit");

    UIContext::Get().ClearFocus();
    InputPtr->Update(1.0f / 60.0f);
    Check(Commits == 1, "Focus loss observed by Update must commit once");
    InputPtr->Update(1.0f / 60.0f);
    Check(Commits == 1, "Subsequent Update must not commit again");
    ResetInteraction();
}

void CheckCameraPanelFold()
{
    std::unique_ptr<ImGuiContext, void(*)(ImGuiContext*)> ImGuiContextOwner(ImGui::CreateContext(), ImGui::DestroyContext);
    Npgs::FCameraOpticsSettings Optics;
    float Fov = 60.0f;
    float Smoothing = 1.0f;
    UIRoot Root;
    auto Panel = std::make_shared<CameraOpticsPanel>(Optics, Fov, Smoothing);
    Panel->SetName("camera");
    Root.AddChild(Panel);
    auto* Header = Root.FindElementByID("camera.header");
    auto* Content = Root.FindElementByID("camera.content");
    auto* Input = Root.FindElementAs<InputField>("camera.content.exposure.valueInput");
    Check(Header && Content && Input && !Content->m_visible, "The camera panel starts folded");

    int Commits = 0;
    const auto Commit = Input->on_commit;
    Input->on_commit = [&](const std::string& Value)
    {
        ++Commits;
        Commit(Value);
    };
    Header->on_click();
    Input->RequestFocus();
    Input->CaptureMouse();
    Input->Update(0.0f);
    *Input->m_target_string = "2.5";
    Header->on_click();
    Check(!Content->m_visible && !Input->IsFocused() && !UIContext::Get().IsCapturing(),
          "Folding the camera panel must clear its focus and capture");
    Check(Commits == 1 && Optics.Exposure == 2.5f, "Folding must commit the camera input once");

    Header->on_click();
    Input->Update(0.0f);
    UIElement Outside;
    Outside.RequestFocus();
    Outside.CaptureMouse();
    Header->on_click();
    Check(Commits == 1 && Outside.IsFocused() && UIContext::Get().m_captured_element == &Outside,
          "Folding again must preserve unrelated interaction and not commit twice");
}

void CheckCameraOutputSelection()
{
    using Npgs::EDisplayOutput;
    std::unique_ptr<ImGuiContext, void(*)(ImGuiContext*)> ImGuiContextOwner(ImGui::CreateContext(), ImGui::DestroyContext);
    float Fov = 60.0f;
    float Smoothing = 1.0f;
    UIRoot Root;
    Npgs::FCameraOpticsSettings Optics;
    Optics.ScRgbAvailable = true;
    Optics.Hdr10Available = true;
    Optics.RequestedOutput = EDisplayOutput::kScRgb;
    auto Panel = std::make_shared<CameraOpticsPanel>(Optics, Fov, Smoothing);
    Panel->SetName("camera");
    Root.AddChild(Panel);
    Check(!Root.FindElementByID("camera.content.sdrButton"), "Unavailable SDR must not appear");
    auto* ScRgb = Root.FindElementAs<TechButton>("camera.content.scRgbButton");
    auto* Hdr10 = Root.FindElementAs<TechButton>("camera.content.hdr10Button");
    Check(ScRgb && Hdr10 && ScRgb->m_selected && !Hdr10->m_selected,
          "Both HDR modes must appear and the starting mode must be selected");
    Root.FindElementByID("camera.header")->on_click();
    Hdr10->on_click();
    Check(Optics.RequestedOutput == EDisplayOutput::kHdr10 && Hdr10->m_selected && !ScRgb->m_selected,
          "Selecting HDR10 must request it directly from scRGB");
    ScRgb->on_click();
    Check(Optics.RequestedOutput == EDisplayOutput::kScRgb && ScRgb->m_selected && !Hdr10->m_selected,
          "Selecting scRGB must request it directly from HDR10");
    Root.RemoveChild(Panel);

    Optics.SdrAvailable = true;
    Optics.ScRgbAvailable = false;
    Optics.Hdr10Available = false;
    Optics.RequestedOutput = EDisplayOutput::kSdr;
    Panel = std::make_shared<CameraOpticsPanel>(Optics, Fov, Smoothing);
    Panel->SetName("camera");
    Root.AddChild(Panel);
    auto* Sdr = Root.FindElementAs<TechButton>("camera.content.sdrButton");
    Check(Sdr && Sdr->m_selected && !Root.FindElementByID("camera.content.scRgbButton") &&
              !Root.FindElementByID("camera.content.hdr10Button"),
          "Only SDR must appear when neither HDR mode is available");
}

void CheckSliderCapture()
{
    auto& Context = UIContext::Get();
    float Value = 0.0f;
    auto Slider = std::make_shared<LinearTechSlider<float>>("Exposure", &Value, 0.0f, 1.0f);
    Slider->Arrange({0, 0, 300, 20});

    auto Press = [&]
    {
        bool Handled = false;
        Slider->HandleMouseEvent({140, 5}, true, true, false, Handled);
        Check(Handled && Slider->m_is_dragging && Slider->m_hovered && Context.m_captured_element == Slider.get(),
              "Pressing the track must start a drag and capture the pointer");
    };

    Press();
    bool Handled = false;
    Slider->HandleMouseEvent({300, 5}, false, false, true, Handled);
    Check(Handled && Value == 1.0f && !Slider->m_is_dragging && !Context.IsCapturing(),
          "Normal release outside the track must apply its coordinate and end the drag");

    Press();
    const float DragValue = Value;
    CommitAndClearInteractionIn(*Slider);
    Check(!Slider->m_is_dragging && !Slider->m_hovered && !Context.IsCapturing() && Value == DragValue,
          "Hiding must end the drag immediately and preserve the last value");

    Press();
    Context.CancelCapture();
    Check(!Slider->m_is_dragging && !Slider->m_hovered && !Context.IsCapturing() && Value == DragValue,
          "External cancellation must end the drag without a release event");

    Press();
    auto Outside = std::make_shared<UIElement>();
    Outside->CaptureMouse();
    Check(!Slider->m_is_dragging && !Slider->m_hovered && Context.m_captured_element == Outside.get(),
          "Replacing the capture owner must end the old drag");

    Press();
    std::unique_ptr<ImGuiContext, void(*)(ImGuiContext*)> ImGuiContextOwner(ImGui::CreateContext(), ImGui::DestroyContext);
    ImGui::GetIO().DisplaySize = {640, 480};
    ImGui::GetIO().MousePos = {300, 5};
    ImGui::GetIO().MouseReleased[0] = true;
    UIRoot Root;
    Context.SetInputBlocked(true);
    Root.Update(1.0f / 60.0f);
    Context.SetInputBlocked(false);
    Check(!Slider->m_is_dragging && !Slider->m_hovered && !Context.IsCapturing() && Value == DragValue,
          "Input blocking must cancel capture before dispatching a pending release");
}

void CheckSliderTextCommit()
{
    float FirstValue = 0.0f;
    float SecondValue = 0.0f;
    LinearTechSlider<float> First("First", &FirstValue, 0.0f, 1.0f);
    LinearTechSlider<float> Second("Second", &SecondValue, 0.0f, 1.0f);
    First.Arrange({0, 0, 300, 20});
    Second.Arrange({0, 20, 300, 20});
    auto& FirstInput = static_cast<InputField&>(*First.m_children.back());
    const auto OriginalCommit = FirstInput.on_commit;
    int Commits = 0;
    FirstInput.on_commit = [&](const std::string& Value)
    {
        ++Commits;
        OriginalCommit(Value);
    };
    *FirstInput.m_target_string = "0.75";
    FirstInput.RequestFocus();

    bool Handled = false;
    Second.HandleMouseEvent({140, 25}, true, true, false, Handled);
    Check(Handled && FirstInput.IsFocused() && Commits == 0 && FirstValue == 0.0f,
          "Dragging a different slider must not commit the focused edit");
    UIContext::Get().CancelCapture();

    Handled = false;
    First.HandleMouseEvent({140, 5}, true, true, false, Handled);
    Check(Handled && !FirstInput.IsFocused() && Commits == 1 && FirstValue > 0.0f && FirstValue < 0.75f,
          "Dragging the same slider must finish its text edit before applying the pointer position");
    UIContext::Get().CancelCapture();
}

void CheckCaptureLifetime()
{
    auto& Context = UIContext::Get();
    UIElement Root;
    auto Container = std::make_shared<UIElement>();
    auto Child = std::make_shared<UIElement>();
    Container->AddChild(Child);
    Root.AddChild(Container);
    Child->CaptureMouse();
    Child->RequestFocus();
    Child->m_clicked = true;
    Child->m_hovered = true;

    Root.RemoveChild(Container);
    Check(!Context.IsCapturing() && !Child->IsFocused() && !Child->m_clicked && !Child->m_hovered,
          "Detaching a retained subtree must clear its focus, capture, press and hover");

    Root.AddChild(Container);
    Child->CaptureMouse();
    Child->RequestFocus();
    Root.ClearChildren();
    Check(!Context.IsCapturing() && !Child->IsFocused(),
          "Clearing all children must also cancel interaction in retained descendants");

    auto LastOwner = std::make_shared<UIElement>();
    LastOwner->CaptureMouse();
    LastOwner.reset();
    Context.CancelCapture();
    Check(!Context.IsCapturing(), "Destroying the captured element must invalidate capture before cancellation");
}

void CheckSubtreeRootsAndIDs()
{
    std::unique_ptr<ImGuiContext, void(*)(ImGuiContext*)> ImGuiContextOwner(ImGui::CreateContext(), ImGui::DestroyContext);
    UIRoot FirstRoot;
    FirstRoot.SetName("first");
    auto Container = std::make_shared<UIElement>();
    auto Middle = std::make_shared<UIElement>();
    auto Leaf = std::make_shared<UIElement>();
    Container->SetName("container");
    Leaf->SetName("leaf");

    FirstRoot.AddChild(Container);
    Check(FirstRoot.FindElementByID("first.container") == Container.get(),
          "The root must index the container before its descendants are added");
    Container->AddChild(Middle);
    Middle->AddChild(Leaf);
    Check(Middle->m_root == &FirstRoot && Leaf->m_root == &FirstRoot,
          "Descendants added after their container must inherit its root");
    Check(FirstRoot.FindElementByID("first.container.leaf") == Leaf.get(),
          "Adding new descendants must invalidate the populated root ID map");

    auto InitiallyUnnamed = std::make_shared<UIElement>();
    Middle->AddChild(InitiallyUnnamed);
    Check(!FirstRoot.FindElementByID("first.container.new"), "Unnamed elements must not be indexed");
    InitiallyUnnamed->SetName("new");
    Check(FirstRoot.FindElementByID("first.container.new") == InitiallyUnnamed.get(),
          "Giving an already dirty element its first name must invalidate the root ID map");

    FirstRoot.RemoveChild(Container);
    Check(!Container->m_root && !Middle->m_root && !Leaf->m_root && !InitiallyUnnamed->m_root,
          "Removing a container must clear the root throughout the retained subtree");
    Check(!Container->m_parent && Middle->m_parent == Container.get() && Leaf->m_parent == Middle.get(),
          "Removing a container must preserve the parent links within its subtree");
    Check(Leaf->GetID() == "container.leaf" && !FirstRoot.FindElementByID("first.container.leaf"),
          "Detached IDs must lose the old prefix and disappear from the old root");

    UIRoot SecondRoot;
    SecondRoot.SetName("second");
    Check(!SecondRoot.FindElementByID("second.container.leaf"), "The second root starts without the subtree");
    SecondRoot.AddChild(Container);
    Check(Container->m_root == &SecondRoot && Middle->m_root == &SecondRoot && Leaf->m_root == &SecondRoot,
          "Attaching an already built subtree must assign the new root throughout");
    Check(SecondRoot.FindElementByID("second.container.leaf") == Leaf.get(),
          "Reattaching the subtree must update its cached paths and the new root's map");
    Leaf->SetName("renamed");
    Check(!SecondRoot.FindElementByID("second.container.leaf")
              && SecondRoot.FindElementByID("second.container.renamed") == Leaf.get(),
          "Renaming a descendant must update its new root's ID map");

    SecondRoot.ClearChildren();
    Check(!Container->m_root && !Middle->m_root && !Leaf->m_root && !Container->m_parent,
          "Clearing the root must detach the subtree");
    Check(Leaf->GetID() == "container.renamed" && !SecondRoot.FindElementByID("second.container.renamed"),
          "Clearing the root must invalidate cached paths and remove all indexed children");
}

void CheckRootDestruction()
{
    std::unique_ptr<ImGuiContext, void(*)(ImGuiContext*)> ImGuiContextOwner(ImGui::CreateContext(), ImGui::DestroyContext);
    auto RetainedBranch = std::make_shared<UIElement>();
    auto BranchLeaf = std::make_shared<UIElement>();
    auto RetainedLeaf = std::make_shared<UIElement>();
    RetainedBranch->SetName("branch");
    BranchLeaf->SetName("child");
    RetainedLeaf->SetName("leaf");
    RetainedBranch->AddChild(BranchLeaf);
    {
        UIRoot Root;
        Root.SetName("root");
        Root.AddChild(RetainedBranch);
        auto Intermediate = std::make_shared<UIElement>();
        Intermediate->SetName("intermediate");
        Intermediate->AddChild(RetainedLeaf);
        Root.AddChild(Intermediate);
        Check(Root.FindElementByID("root.branch.child") == BranchLeaf.get()
                  && Root.FindElementByID("root.intermediate.leaf") == RetainedLeaf.get(),
              "Bottom-up construction must support ID lookup after attachment to a root");
        BranchLeaf->RequestFocus();
        RetainedLeaf->CaptureMouse();
        RetainedLeaf->m_clicked = true;
    }

    Check(!RetainedBranch->m_root && !BranchLeaf->m_root && !RetainedLeaf->m_root,
          "Surviving elements must not keep a pointer to a destroyed root");
    Check(!RetainedBranch->m_parent && BranchLeaf->m_parent == RetainedBranch.get() && !RetainedLeaf->m_parent,
          "Survivors must keep live parents and drop destroyed parents");
    RetainedLeaf->SetName("newLeaf");
    Check(BranchLeaf->GetID() == "branch.child" && RetainedLeaf->GetID() == "newLeaf",
          "Retained descendants must remain usable after their root has been destroyed");
    Check(!BranchLeaf->IsFocused() && !UIContext::Get().IsCapturing() && !RetainedLeaf->m_clicked,
          "Destroying a root must clear interaction of surviving descendants");
}

void CheckReleaseCallback()
{
    auto& Context = UIContext::Get();
    UIElement Root;
    auto Button = std::make_shared<TechBorderPanel>();
    auto Other = std::make_shared<UIElement>();
    Root.AddChild(Button);
    Button->on_click = [&]
    {
        Check(!Context.IsCapturing(), "Capture must be released before invoking the click callback");
        Root.RemoveChild(Button);
        Other->CaptureMouse();
    };

    bool Handled = false;
    Button->HandleMouseEvent({10, 10}, true, true, false, Handled);
    Check(Handled && Context.m_captured_element == Button.get(), "Button press must take capture");
    // Retain the button until the derived mouse handler returns.
    Context.m_captured_element->HandleMouseEvent({10, 10}, false, false, true, Handled);
    Check(!Button->m_parent && Root.m_children.empty() && Context.m_captured_element == Other.get(),
          "A release callback may detach the retained button and capture the pointer elsewhere");
}
}

int main()
{
    try
    {
        CheckCommitOnHide();
        CheckSubtreeBoundaries();
        CheckNormalFocusLoss();
        CheckCameraPanelFold();
        CheckCameraOutputSelection();
        CheckSliderCapture();
        CheckSliderTextCommit();
        CheckCaptureLifetime();
        CheckSubtreeRootsAndIDs();
        CheckRootDestruction();
        CheckReleaseCallback();
        std::cout << "UI hide interaction and subtree ownership checks passed\n";
    }
    catch (const std::exception& Error)
    {
        std::cerr << "UI hide interaction regression: " << Error.what() << '\n';
        return 1;
    }
}
