#include "config/voice_config.h"
#include "settings/platform_hooks.h"
#include "win_hotkey_parse.h"
#include <QScopeGuard>
#include <mmdeviceapi.h>
#include <windows.h>
#include <wrl/client.h>

// Requires DEFINE_PROPERTYKEY from mmdeviceapi.h via propsys.h.
#include <functiondiscoverykeys_devpkey.h>

bool validHotkey(const QString &text) {
  return vt::parseHotkey(text.simplified().toUpper().toStdString()).has_value();
}
bool validateWinImport(const QJsonObject &doc, QString &error) {
  const auto general = doc["general"].toObject();
  const auto mode = general["injection_mode"].toString("unicode");
  const auto preview = doc["ui"].toObject()["preview_position"].toString("bar");
  if (!validHotkey(general["hotkey"].toString("F8")) ||
      (mode != "unicode" && mode != "clipboard") ||
      !VoiceConfig::validPreviewPosition(preview)) {
    error = "无法识别配置中的快捷键、文本输入方式或实时预览设置";
    return false;
  }
  return true;
}
QStringList captureAudioDevices() {
  using Microsoft::WRL::ComPtr;
  QStringList names;
  const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  if (FAILED(init) && init != RPC_E_CHANGED_MODE)
    return names;
  const auto cleanup = qScopeGuard([init] {
    if (SUCCEEDED(init))
      CoUninitialize();
  });
  ComPtr<IMMDeviceEnumerator> enumerator;
  ComPtr<IMMDeviceCollection> devices;
  UINT count = 0;
  if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              IID_PPV_ARGS(enumerator.GetAddressOf()))) ||
      FAILED(enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE,
                                            devices.GetAddressOf())) ||
      FAILED(devices->GetCount(&count)))
    return names;
  for (UINT i = 0; i < count; ++i) {
    ComPtr<IMMDevice> device;
    ComPtr<IPropertyStore> props;
    PROPVARIANT value{};
    if (SUCCEEDED(devices->Item(i, device.GetAddressOf())) &&
        SUCCEEDED(device->OpenPropertyStore(STGM_READ, props.GetAddressOf())) &&
        SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &value)) &&
        value.vt == VT_LPWSTR && value.pwszVal)
      names.append(QString::fromWCharArray(value.pwszVal));
    PropVariantClear(&value);
  }
  return names;
}
QString platformStatus(bool online) {
  return online ? "● 语音输入就绪" : "○ 请检查语音配置";
}
bool prepareSkinDirectory(VoiceConfig &source, QString &error) {
  return !source.root.isEmpty() ||
         source.save(QJsonObject{{"schema_version", 1}}, error);
}
