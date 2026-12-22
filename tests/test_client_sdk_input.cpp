#include <catch2/catch_test_macros.hpp>

#include "ImGuiVRHelperClientSDK.h"

#include <initializer_list>
#include <utility>

namespace
{
	using namespace ImGuiVRHelperPluginAPI;

	constexpr float kPanelSize = 400.0f;
	constexpr int kFieldLostLimit = 60;

	class FakeHelper final : public IImGuiVRHelperInterface006
	{
	public:
		uint32_t GetBuildNumber() override { return 0; }
		uint32_t RegisterClient(const char*, const char*, OnFrameFn onFrame, void* user, uint32_t) override
		{
			m_onFrame = onFrame;
			m_user = user;
			return 1;
		}
		void UnregisterClient(uint32_t) override {}
		bool GetPanel(uint32_t, PanelHandle*) override { return false; }
		bool GetPointer(uint32_t, float* u, float* v, uint32_t*) override
		{
			*u = pointer.x / kPanelSize;
			*v = pointer.y / kPanelSize;
			return true;
		}
		ComboId RegisterCombo(uint32_t, const InputCombo*, std::size_t, float, const char*, ComboRebindFn, void*) override { return 0; }
		bool ComboFired(ComboId) override { return false; }
		void StartComboRecording(uint32_t, const char*, ComboRecordedFn, void*, float) override {}
		void CancelComboRecording(uint32_t) override {}
		bool IsOverlayVisible() override { return visible; }
		void RequestFocus(uint32_t) override {}
		void ReleaseFocus(uint32_t) override {}
		void TriggerHaptic(uint32_t, uint32_t, uint32_t, float, float) override {}
		bool ImportLegacySettings(const char*) override { return false; }
		void FeedVREvent(uint32_t, uint32_t, bool, float, float) override {}
		bool IsDashboardVisible() override { return false; }
		void RebindCombo(ComboId, const InputCombo*, std::size_t) override {}

		void SetKeyboardActive(uint32_t, bool active, const char*) override
		{
			keyboardOpens += active && !keyboard;
			keyboard = active;
		}
		uint32_t GetKeyboardText(uint32_t, char* out, uint32_t) override
		{
			*out = '\0';
			return 0;
		}
		bool ConsumeKeyboardClosed(uint32_t) override { return std::exchange(dismissed, false); }

		void SetComboOffPanel(ComboId, bool) override {}
		void SubmitWorldQuads(uint32_t, const WorldQuad*, std::size_t) override {}
		void RequestReposition(uint32_t) override {}
		void SetHudPlane(uint32_t, float, float) override {}

		void Hold(std::initializer_list<Button> buttons)
		{
			Frame frame{};
			frame.struct_size = sizeof(frame);
			for (const Button button : buttons)
				frame.right.buttons_held |= 1u << static_cast<uint32_t>(button);
			m_onFrame(&frame, m_user);
		}

		ImVec2 pointer{ kPanelSize - 1.0f, kPanelSize - 1.0f };
		bool visible = false;
		bool keyboard = false;
		bool dismissed = false;
		int keyboardOpens = 0;

	private:
		OnFrameFn m_onFrame = nullptr;
		void* m_user = nullptr;
	};

	FakeHelper* g_helper = nullptr;

	struct Menu
	{
		Menu()
		{
			g_helper = &helper;
			ImGui::CreateContext();
			ImGuiIO& io = ImGui::GetIO();
			io.IniFilename = nullptr;
			io.DisplaySize = ImVec2(kPanelSize, kPanelSize);
			io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
			REQUIRE(client.Connect("test", "1", 0));
		}

		~Menu()
		{
			client.Disconnect();
			ImGui::DestroyContext();
			g_helper = nullptr;
		}

		void Frame()
		{
			helper.visible = open;
			client.PumpKeyboard();
			client.PumpInput(open);
			if (!open)
				return;

			ImGuiIO& io = ImGui::GetIO();
			io.DeltaTime = 1.0f / 90.0f;
			ImGui::NewFrame();
			ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
			ImGui::SetNextWindowSize(ImVec2(kPanelSize, kPanelSize));
			ImGui::Begin("menu", nullptr, ImGuiWindowFlags_NoDecoration);
			if (showField) {
				if (std::exchange(focusField, false))
					ImGui::SetKeyboardFocusHere();
				ImGui::InputText("##field", text, sizeof(text));
				fieldCenter = ImVec2((ImGui::GetItemRectMin().x + ImGui::GetItemRectMax().x) * 0.5f,
					(ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f);
			}
			ImGui::End();
			ImGui::Render();
		}

		void Frames(int count)
		{
			for (int i = 0; i < count; ++i)
				Frame();
		}

		void Tap(Button button)
		{
			helper.Hold({ button });
			Frames(3);
			helper.Hold({});
			Frames(3);
		}

		void ClickField()
		{
			helper.pointer = fieldCenter;
			Frames(2);
			Tap(Button::TriggerClick);
		}

		FakeHelper helper;
		Client client;
		ImVec2 fieldCenter{};
		char text[32]{};
		bool open = true;
		bool showField = true;
		bool focusField = false;
	};
}

namespace ImGuiVRHelperPluginAPI
{
	IImGuiVRHelperInterface001* GetImGuiVRHelperInterface001() { return g_helper; }
	IImGuiVRHelperInterface002* GetImGuiVRHelperInterface002() { return g_helper; }
	IImGuiVRHelperInterface003* GetImGuiVRHelperInterface003() { return g_helper; }
	IImGuiVRHelperInterface004* GetImGuiVRHelperInterface004() { return g_helper; }
	IImGuiVRHelperInterface005* GetImGuiVRHelperInterface005() { return g_helper; }
	IImGuiVRHelperInterface006* GetImGuiVRHelperInterface006() { return g_helper; }
}

TEST_CASE("A mouse button lost while a menu is closed does not stay held", "[client-sdk]")
{
	Menu menu;
	menu.Frames(3);
	ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
	menu.Frames(2);
	REQUIRE(ImGui::GetIO().MouseDown[ImGuiMouseButton_Left]);

	menu.open = false;
	menu.Frames(3);
	menu.open = true;
	menu.Frames(2);

	CHECK_FALSE(ImGui::GetIO().MouseDown[ImGuiMouseButton_Left]);
}

TEST_CASE("Clicking a text field opens the keyboard", "[client-sdk]")
{
	Menu menu;
	menu.Frames(3);
	menu.ClickField();

	CHECK(menu.helper.keyboard);
}

TEST_CASE("Focusing a text field from code leaves the keyboard closed", "[client-sdk]")
{
	Menu menu;
	menu.Frames(3);
	menu.focusField = true;
	menu.Frames(5);

	REQUIRE(ImGui::GetIO().WantTextInput);
	CHECK(menu.helper.keyboardOpens == 0);
}

TEST_CASE("Clicking a field already focused from code opens the keyboard", "[client-sdk]")
{
	Menu menu;
	menu.Frames(3);
	menu.focusField = true;
	menu.Frames(5);
	menu.ClickField();

	CHECK(menu.helper.keyboard);
}

TEST_CASE("Activating a field with the controller button opens the keyboard", "[client-sdk]")
{
	Menu menu;
	ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
	menu.Frames(3);
	menu.focusField = true;
	menu.Frames(3);
	ImGui::ClearActiveID();
	menu.Frames(3);
	menu.helper.keyboardOpens = 0;
	menu.Tap(Button::AX);

	REQUIRE(ImGui::GetIO().WantTextInput);
	CHECK(menu.helper.keyboard);
}

TEST_CASE("The keyboard closes when its field disappears", "[client-sdk]")
{
	Menu menu;
	menu.Frames(3);
	menu.ClickField();
	REQUIRE(menu.helper.keyboard);

	menu.showField = false;
	menu.Frames(kFieldLostLimit);

	CHECK_FALSE(menu.helper.keyboard);
}

TEST_CASE("Reopening a menu does not bring back its keyboard", "[client-sdk]")
{
	Menu menu;
	menu.Frames(3);
	menu.ClickField();
	REQUIRE(menu.helper.keyboard);

	menu.open = false;
	menu.Frames(kFieldLostLimit);
	menu.helper.keyboardOpens = 0;
	menu.open = true;
	menu.Frames(kFieldLostLimit);

	CHECK(menu.helper.keyboardOpens == 0);
	CHECK_FALSE(menu.helper.keyboard);
}

TEST_CASE("The keyboard stays closed while its menu is closed", "[client-sdk]")
{
	Menu menu;
	menu.Frames(3);
	menu.ClickField();
	REQUIRE(menu.helper.keyboard);
	menu.helper.keyboardOpens = 0;

	menu.open = false;
	menu.Frames(200);

	CHECK(menu.helper.keyboardOpens == 0);
}

TEST_CASE("Clearing mouse state falls back to ClearInputKeys", "[client-sdk]")
{
	struct OldImGuiIO
	{
		void ClearInputKeys() { cleared = true; }
		bool cleared = false;
	} io;
	ClearMouseState(io);

	CHECK(io.cleared);
}
