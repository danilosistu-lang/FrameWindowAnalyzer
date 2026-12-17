#pragma once
typedef int FMOD_RESULT;
typedef int FMOD_OPENSTATE;
typedef int FMOD_SOUND_FORMAT;
namespace FMOD {
class System; class Sound; class ChannelGroup; class Channel; class DSP; class SoundGroup; class DSPConnection; class Reverb;
class Geometry; class SyncPoint; class SoundGroupI;
template <class T> class Handle { public: T* p; };
}
#define FMOD_OK 0
