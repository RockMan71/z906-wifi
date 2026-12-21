// Small web interface: status page, traffic log and firmware upload.
#pragma once
namespace web {
void begin(bool with_firmware_upload);
void loop();
}  // namespace web
