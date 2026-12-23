#include "app/connection/ConnectionWindow.h"

#include <Button.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>

#include <charconv>

#include "app/AppServices.h"
#include "app/support/Worker.h"
#include "core/db/DbSession.h"
#include "core/db/MetadataService.h"
#include "core/db/ServerVersion.h"
#include "core/text/Ascii.h"

namespace spyhop {

namespace {

constexpr uint32 kMessageAccept = 'acpt';
constexpr uint32 kMessageCancel = 'cncl';
constexpr uint32 kMessageTest = 'test';

constexpr SslMode kSslModes[]
	= { SslMode::None, SslMode::Preferred, SslMode::Required, SslMode::VerifyCA, SslMode::VerifyFull };


// What the choices of the encryption menu say
const char*
Describe(SslMode mode)
{
	switch (mode) {
		case SslMode::None: return "Never";
		case SslMode::Preferred: return "When the server offers it";
		case SslMode::Required: return "Always";
		case SslMode::VerifyCA: return "Always, and check the certificate";
		case SslMode::VerifyFull: return "Always, and check certificate and host name";
	}
	return "";
}


std::string
TrimmedText(const BTextControl* control)
{
	return std::string(Ascii::Trim(control->Text()));
}


// The number in a field, or empty when it is something else or outside the range
std::optional<int>
ReadNumber(const BTextControl* control, int lowest, int highest)
{
	const std::string text = TrimmedText(control);
	int number = 0;
	const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
	if (error != std::errc() || end != text.data() + text.size() || number < lowest || number > highest)
		return std::nullopt;
	return number;
}


// Connects and tells what was found. Throws DbError.
std::string
DescribeServer(const ConnectionProfile& profile, const std::string& password)
{
	DbSession session(profile, password);
	const std::string version = MetadataService(session).GetServerVersion();
	const std::string cipher = session.Cipher();
	return "Connected to " + std::string(IsMariaDbVersion(version) ? "MariaDB " : "MySQL ") + version + ". "
		+ (cipher.empty() ? "The connection is NOT encrypted." : "The connection is encrypted (" + cipher + ").");
}

} // namespace


// #pragma mark - ConnectionWindow


ConnectionWindow::ConnectionWindow(const ConnectionProfile& profile)
	:
	ModalWindow("Set Up Connection"),
	fProfile(profile)
{
	fTasks = std::make_shared<TaskQueue>(BMessenger(this));

	// The fields
	fName = new BTextControl("name", "Connection name:", profile.name.c_str(), nullptr);
	fHost = new BTextControl("host", "Host name:", profile.host.c_str(), nullptr);
	fPort = new BTextControl("port", "Port:", std::to_string(profile.port).c_str(), nullptr);
	fUserName = new BTextControl("user name", "User name:", profile.userName.c_str(), nullptr);
	fPassword = new BTextControl("password", "Password:", "", nullptr);
	fPassword->TextView()->HideTyping(true);
	if (profile.storePassword)
		fPassword->SetToolTip("Leave this empty to keep the saved password.");
	fStorePassword = new BCheckBox("store password", "Save password in the Haiku key store", nullptr);
	fStorePassword->SetValue(profile.storePassword ? B_CONTROL_ON : B_CONTROL_OFF);
	fDefaultSchema = new BTextControl("default schema", "Default schema:", profile.defaultSchema.value_or("").c_str(),
		nullptr);
	fTimeout = new BTextControl("timeout", "Connect timeout (s):", std::to_string(profile.connectTimeoutSeconds).c_str(),
		nullptr);
	fCompression = new BCheckBox("compression", "Compress the connection", nullptr);
	fCompression->SetValue(profile.useCompression ? B_CONTROL_ON : B_CONTROL_OFF);
	fCompression->SetToolTip("Large results arrive faster over a slow or distant link. On a fast local network this is\n"
		"usually slower. Used only when the server supports it, for connections opened from now on.");

	// The choices for the encryption
	BPopUpMenu* sslMenu = new BPopUpMenu("ssl mode");
	for (const SslMode mode : kSslModes) {
		BMenuItem* item = new BMenuItem(Describe(mode), nullptr);
		item->SetMarked(mode == profile.sslMode);
		sslMenu->AddItem(item);
	}
	fSslMode = new BMenuField("ssl mode", "Encrypt (SSL/TLS):", sslMenu);

	// The result of the test. A text view, because an error can be long and is worth copying.
	fStatus = new BTextView("status");
	fStatus->MakeEditable(false);
	fStatus->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fStatus->SetExplicitMinSize(BSize(420, 48));
	fStatus->SetExplicitPreferredSize(BSize(420, 48));

	// The buttons
	fTestButton = new BButton("test", "Test connection", new BMessage(kMessageTest));
	BButton* cancelButton = new BButton("cancel", "Cancel", new BMessage(kMessageCancel));
	BButton* okButton = new BButton("ok", "Save", new BMessage(kMessageAccept));

	// Labels on the left, fields on the right
	fPort->SetExplicitMaxSize(BSize(130, B_SIZE_UNSET));
	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
			.Add(fName->CreateLabelLayoutItem(), 0, 0)
			.Add(fName->CreateTextViewLayoutItem(), 1, 0, 2)
			.Add(fHost->CreateLabelLayoutItem(), 0, 1)
			.Add(fHost->CreateTextViewLayoutItem(), 1, 1)
			.Add(fPort, 2, 1)
			.Add(fUserName->CreateLabelLayoutItem(), 0, 2)
			.Add(fUserName->CreateTextViewLayoutItem(), 1, 2, 2)
			.Add(fPassword->CreateLabelLayoutItem(), 0, 3)
			.Add(fPassword->CreateTextViewLayoutItem(), 1, 3, 2)
			.Add(fStorePassword, 1, 4, 2)
			.Add(fDefaultSchema->CreateLabelLayoutItem(), 0, 5)
			.Add(fDefaultSchema->CreateTextViewLayoutItem(), 1, 5, 2)
			.Add(fSslMode->CreateLabelLayoutItem(), 0, 6)
			.Add(fSslMode->CreateMenuBarLayoutItem(), 1, 6, 2)
			.Add(fTimeout->CreateLabelLayoutItem(), 0, 7)
			.Add(fTimeout->CreateTextViewLayoutItem(), 1, 7, 2)
			.Add(fCompression, 1, 8, 2)
		.End()
		.Add(fStatus)
		.AddGroup(B_HORIZONTAL)
			.Add(fTestButton)
			.AddGlue()
			.Add(cancelButton)
			.Add(okButton)
		.End();

	SetDefaultButton(okButton);
	fName->MakeFocus();
	fName->TextView()->SelectAll();
}


bool
ConnectionWindow::Edit(BWindow* owner, ConnectionProfile& profile, std::optional<std::string>& newPassword)
{
	ModalPointer<ConnectionWindow> window(new ConnectionWindow(profile));
	if (!window->Go(owner))
		return false;
	profile = window->fProfile;
	newPassword = window->fNewPassword;
	return true;
}


void
ConnectionWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageAccept:
			Accept();
			break;

		case kMessageCancel:
			Close(false);
			break;

		case kMessageTest:
			TestConnection();
			break;

		case TaskQueue::kMessageRunTasks:
			fTasks->RunAll();
			break;

		default:
			ModalWindow::MessageReceived(message);
			break;
	}
}


std::optional<ConnectionProfile>
ConnectionWindow::ReadFields()
{
	const auto refuse = [this](const char* reason, BTextControl* control) {
		ShowStatus(reason, B_FAILURE_COLOR);
		control->MakeFocus();
		return std::nullopt;
	};

	// The id and everything the dialog does not show stay as they were
	ConnectionProfile profile = fProfile;
	profile.name = TrimmedText(fName);
	if (profile.name.empty())
		return refuse("Enter a name for the connection.", fName);
	profile.host = TrimmedText(fHost);
	if (profile.host.empty())
		return refuse("Enter the host name or address of the server.", fHost);
	const std::optional<int> port = ReadNumber(fPort, 1, 65535);
	if (!port)
		return refuse("The port must be a number from 1 to 65535. MySQL and MariaDB normally use 3306.", fPort);
	profile.port = *port;
	profile.userName = TrimmedText(fUserName);
	if (profile.userName.empty())
		return refuse("Enter a user name.", fUserName);
	const std::optional<int> timeout = ReadNumber(fTimeout, 1, 600);
	if (!timeout)
		return refuse("The connect timeout must be a number of seconds from 1 to 600.", fTimeout);
	profile.connectTimeoutSeconds = *timeout;

	const std::string schema = TrimmedText(fDefaultSchema);
	profile.defaultSchema = schema.empty() ? std::nullopt : std::optional<std::string>(schema);
	profile.storePassword = fStorePassword->Value() == B_CONTROL_ON;
	profile.useCompression = fCompression->Value() == B_CONTROL_ON;
	profile.sslMode = kSslModes[fSslMode->Menu()->IndexOf(fSslMode->Menu()->FindMarked())];
	return profile;
}


void
ConnectionWindow::ShowStatus(const std::string& text, color_which colour)
{
	const rgb_color textColour = ui_color(colour);
	fStatus->SetText("");
	fStatus->SetFontAndColor(be_plain_font, B_FONT_ALL, &textColour);
	fStatus->Insert(text.c_str());
}


std::optional<std::string>
ConnectionWindow::TypedPassword() const
{
	const std::string password = fPassword->Text();
	return password.empty() ? std::nullopt : std::optional<std::string>(password);
}


void
ConnectionWindow::TestConnection()
{
	const std::optional<ConnectionProfile> profile = ReadFields();
	if (!profile)
		return;

	// The window stays usable while the test waits for the server
	fTestButton->SetEnabled(false);
	ShowStatus("Connecting…", B_PANEL_TEXT_COLOR);
	const bool hasSavedPassword = fProfile.storePassword;
	RunInBackground([this, tasks = fTasks, profile = *profile, typed = TypedPassword(), hasSavedPassword] {
		std::string text;
		bool succeeded = false;
		try {
			// An empty field stands for the saved password
			std::optional<std::string> password = typed;
			if (!password && hasSavedPassword)
				password = AppServices::Get().passwords.Load(profile.id);
			text = DescribeServer(profile, password.value_or(""));
			succeeded = true;
		} catch (const std::exception& error) {
			text = error.what();
		}
		tasks->Post([this, text, succeeded] {
			fTestButton->SetEnabled(true);
			ShowStatus(text, succeeded ? B_SUCCESS_COLOR : B_FAILURE_COLOR);
		});
	});
}


void
ConnectionWindow::Accept()
{
	const std::optional<ConnectionProfile> profile = ReadFields();
	if (!profile)
		return;
	fProfile = *profile;
	fNewPassword = TypedPassword();
	Close(true);
}


// #pragma mark - PasswordWindow


PasswordWindow::PasswordWindow(const ConnectionProfile& profile, bool shouldSave)
	:
	ModalWindow("Password")
{
	const std::string text = "Password for " + profile.Summary() + " (" + profile.name + "):";
	fPassword = new BTextControl("password", nullptr, "", nullptr);
	fPassword->TextView()->HideTyping(true);
	fPassword->SetExplicitMinSize(BSize(320, B_SIZE_UNSET));
	fSave = new BCheckBox("save", "Save password in the Haiku key store", nullptr);
	fSave->SetValue(shouldSave ? B_CONTROL_ON : B_CONTROL_OFF);
	BButton* cancelButton = new BButton("cancel", "Cancel", new BMessage(kMessageCancel));
	BButton* okButton = new BButton("ok", "Connect", new BMessage(kMessageAccept));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(new BStringView("question", text.c_str()))
		.Add(fPassword)
		.Add(fSave)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancelButton)
			.Add(okButton)
		.End();
	SetDefaultButton(okButton);
	fPassword->MakeFocus();
}


std::optional<std::string>
PasswordWindow::Ask(BWindow* owner, const ConnectionProfile& profile, bool& shouldSave)
{
	ModalPointer<PasswordWindow> window(new PasswordWindow(profile, shouldSave));
	if (!window->Go(owner))
		return std::nullopt;
	shouldSave = window->fSave->Value() == B_CONTROL_ON;
	return std::string(window->fPassword->Text());
}


void
PasswordWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMessageAccept:
			Close(true);
			break;

		case kMessageCancel:
			Close(false);
			break;

		default:
			ModalWindow::MessageReceived(message);
			break;
	}
}

} // namespace spyhop
