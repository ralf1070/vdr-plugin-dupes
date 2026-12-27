#include <vdr/plugin.h>
#include <vdr/device.h>
class cDummyDev : public cDevice {
public:
  virtual bool HasDecoder(void) const override { return true; }
  virtual bool SetPlayMode(ePlayMode) override { return true; }
  virtual int PlayVideo(const uchar *, int Length) override { return Length; }
  virtual int PlayAudio(const uchar *, int Length, uchar) override { return Length; }
  virtual bool Poll(cPoller &, int) override { return true; }
  };
class cPluginDummydev : public cPlugin {
public:
  virtual const char *Version(void) override { return "0"; }
  virtual const char *Description(void) override { return "dummy device for tests"; }
  virtual bool Initialize(void) override { new cDummyDev; return true; }
  };
VDRPLUGINCREATOR(cPluginDummydev);
