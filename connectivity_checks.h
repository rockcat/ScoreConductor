// Phones and laptops test for internet access by requesting a known page. Giving the
// answer they expect stops them opening a sign-in window when they join the network.
#pragma once
#include <ESPAsyncWebServer.h>

#define APPLE_SUCCESS "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>"

struct ConnectivityCheck {
  const char* path;
  int status;
  const char* type;
  const char* body;
};

const ConnectivityCheck connectivityChecks[] = {
  {"/hotspot-detect.html", 200, "text/html", APPLE_SUCCESS},          // iPhone, iPad, Mac
  {"/library/test/success.html", 200, "text/html", APPLE_SUCCESS},
  {"/generate_204", 204, "", ""},                                     // Android, Chrome
  {"/gen_204", 204, "", ""},
  {"/connecttest.txt", 200, "text/plain", "Microsoft Connect Test"},  // Windows
  {"/ncsi.txt", 200, "text/plain", "Microsoft NCSI"},
  {"/success.txt", 200, "text/plain", "success\n"},                   // Firefox
};

inline void addConnectivityChecks(AsyncWebServer& server) {
  for (const ConnectivityCheck& check : connectivityChecks) {
    server.on(check.path, HTTP_ANY, [&check](AsyncWebServerRequest* request) {
      if (check.status == 204) request->send(204);
      else request->send(check.status, check.type, check.body);
    });
  }
}

// Apple devices sometimes test other addresses, but always identify themselves
inline bool isAppleCheck(AsyncWebServerRequest* request) {
  return request->header("User-Agent").startsWith("CaptiveNetworkSupport");
}
