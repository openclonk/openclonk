// Release assets are fetched by the browser shell before starting the engine.
#include "C4Include.h"
#include "network/C4HTTP.h"

C4HTTPClient::C4HTTPClient() = default;
C4HTTPClient::~C4HTTPClient() = default;
bool C4HTTPClient::Init() { return true; }

bool C4HTTPClient::Query(const StdBuf &, bool binary)
{
	fBinary = binary;
	SetError("This service is unavailable in the browser build.");
	return false;
}

void C4HTTPClient::Cancel(const char *reason) { SetError(reason); }
void C4HTTPClient::Clear()
{
	Error.clear();
	URL.clear();
	ServerName.clear();
	ServerAddr.Clear();
	ResultBin.Clear();
	ResultString.clear();
}

bool C4HTTPClient::SetServer(const char *address)
{
	URL = address ? address : "";
	ServerName = URL;
	return !URL.empty();
}

void C4HTTPClient::SetExpectedResponseType(ResponseType) {}
bool C4HTTPClient::Execute(int, pollfd *) { return true; }
C4TimeMilliseconds C4HTTPClient::GetNextTick(C4TimeMilliseconds now) { return now + 1000; }
void C4HTTPClient::GetFDs(std::vector<pollfd> &) {}
