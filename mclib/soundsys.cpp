//---------------------------------------------------------------------------
// soundsys.cpp - This file is the sound system code
//
//---------------------------------------------------------------------------//
// Copyright (C) Microsoft Corporation. All rights reserved.                 //
//===========================================================================//

//---------------------------------------------------------------------------
// Include files
#ifndef SOUNDSYS_H
#include"soundsys.h"
#endif

#ifndef SOUNDS_H
#include"sounds.h"
#endif

#ifndef CAMERA_H
#include"camera.h"
#endif

#include "platform_stdlib.h" // _splitpath

//---------------------------------------------------------------------------
// static globals
bool useSound = TRUE;
bool useMusic = TRUE;

long DigitalMasterVolume = 0;
long MusicVolume = 0;
long sfxVolume = 0;
long RadioVolume = 0;
long BettyVolume = 0;

#define MAX_SENSOR_UPDATE_TIME		(5.0f)	//Seconds

float		SoundSystem::digitalMasterVolume = 0.99f;
float		SoundSystem::SFXVolume = 0.6f;
float		SoundSystem::musicVolume = 0.4f;
float		SoundSystem::radioVolume = 0.6f;
float		SoundSystem::bettyVolume = 0.7f;
long		SoundSystem::largestSensorContact = -1;

#define FALLOFF_DISTANCE			(1500.0f)
//---------------------------------------------------------------------------
// class SoundSystem 
//---------------------------------------------------------------------------
void SoundSystem::destroy (void)
{
	if (soundHeap)
	{
		soundHeap->destroy();

		delete soundHeap;
		soundHeap = NULL;
	}

    delete soundDataFile;
    soundDataFile = NULL;
    delete bettyDataFile;
    bettyDataFile = NULL;
    delete supportDataFile;
    supportDataFile = NULL;

}

//---------------------------------------------------------------------------
long SoundSystem::init (const char *soundFileName)
{
	if (useSound)
	{
		FullPathFileName soundName;
		soundName.init(soundPath,soundFileName,".snd");
		
		FitIniFile soundFile;
		long result = soundFile.open(soundName);
		gosASSERT(result == NO_ERR);

		result = soundFile.seekBlock("SoundSetup");
		gosASSERT(result == NO_ERR);

		result = soundFile.readIdULong("soundHeapSize",soundHeapSize);
		gosASSERT(result == NO_ERR);
		
		result = soundFile.readIdFloat("MaxSoundDistance",maxSoundDistance);
		gosASSERT(result == NO_ERR);

		soundHeap = new UserHeap;
		gosASSERT(soundHeap != NULL);

		result = soundHeap->init(soundHeapSize,"SOUND");
		gosASSERT(result == NO_ERR);

		//-----------------------------------------------------------------------
		// Startup the Sound packet File with the sound Blocks in it.
		// This works by sound ID.  The sound ID is the packet number.
		// When ordered to play a sample, the sound system check to see if that
		// sound ID is in the cache.  If not, it is loaded.  If there is no more
		// room, any idle sounds are flushed in order of priority.
		soundDataFile = new PacketFile;
		gosASSERT(soundDataFile != NULL);
		
		FullPathFileName soundDataPath;
		soundDataPath.init(CDsoundPath,soundFileName,".pak");
		
		result = soundDataFile->open(soundDataPath);
		gosASSERT(result == NO_ERR);
		
		bettyDataFile = new PacketFile;
		gosASSERT(bettyDataFile != NULL);
		
		FullPathFileName bettyDataPath;
		bettyDataPath.init(CDsoundPath,"Betty",".pak");
		
		result = bettyDataFile->open(bettyDataPath);
		gosASSERT(result == NO_ERR);

		numBettySamples = bettyDataFile->getNumPackets();
		
		supportDataFile = new PacketFile;
		gosASSERT(supportDataFile != NULL);
		
		FullPathFileName supportDataPath;
		supportDataPath.init(CDsoundPath,"support",".pak");
		
		result = supportDataFile->open(supportDataPath);
		gosASSERT(result == NO_ERR);

		numSupportSamples = supportDataFile->getNumPackets();
 		//-----------------------------------------------------------------------
		// Load all of the sound Bite data.  Do not load actual packet unless
		// preload field is TRUE.
		result = soundFile.seekBlock("SoundBites");
		gosASSERT(result == NO_ERR);

		result = soundFile.readIdULong("numBites",numSoundBites);
		gosASSERT(result == NO_ERR);

		//-----------------------------------------------------------------------
		// Preallocate SoundBites
		sounds = (SoundBite *)soundHeap->Malloc(sizeof(SoundBite) * numSoundBites);
		gosASSERT(sounds != NULL);
		memset(sounds,0,sizeof(SoundBite) * numSoundBites);
		
		for (long i=0;i<(long)numSoundBites;i++)
		{
			char biteBlock[20];
			snprintf(biteBlock, sizeof(biteBlock),"SoundBite%ld",i);
			
			result = soundFile.seekBlock(biteBlock);
			gosASSERT(result == NO_ERR);
			
			result = soundFile.readIdULong("priority",sounds[i].priority);
			gosASSERT(result == NO_ERR);
			
			result = soundFile.readIdULong("cache",sounds[i].cacheStatus);
			gosASSERT(result == NO_ERR);
			
			result = soundFile.readIdULong("soundId",sounds[i].soundId);
			gosASSERT(result == NO_ERR);
			
			preloadSoundBite(i);		//ALWAYS Preload!!!!!!!!!!!!!

			result = soundFile.readIdFloat("volume",sounds[i].volume);
			gosASSERT(result == NO_ERR);
		}		

		//---------------------------------------------------------------
		// Load the digital Music Data Strings
		result = soundFile.seekBlock("DigitalMusic");
		gosASSERT(result == NO_ERR);
			
		result = soundFile.readIdLong("NumDMS",numDMS);
		gosASSERT(result == NO_ERR);

		result = soundFile.readIdFloat("StreamFadeDownTime",streamFadeDownTime);
		gosASSERT(result == NO_ERR);

		result = soundFile.readIdULong("StreamBitDepth",digitalStreamBitDepth);
		gosASSERT(result == NO_ERR);
			
		result = soundFile.readIdULong("StreamChannels",digitalStreamChannels);
		gosASSERT(result == NO_ERR);

		digitalMusicIds = (char **)soundHeap->Malloc(sizeof(char *) * numDMS);
		gosASSERT(digitalMusicIds != NULL);
			
		digitalMusicLoopFlags = (bool *)soundHeap->Malloc(sizeof(bool)*numDMS);
		gosASSERT(digitalMusicLoopFlags != NULL);

		digitalMusicVolume = (float *)soundHeap->Malloc(sizeof(float) * numDMS);
			
		for (int i=0;i<numDMS;i++)
		{
			char digitalMSId[20];
			sprintf(digitalMSId,"DMS%d",i);
			
			char digitalMSBId[20];
			sprintf(digitalMSBId,"DMSLoop%d",i);

			char digitalMSVId[25];
			sprintf(digitalMSVId,"DMSVolume%d",i);
			
			digitalMusicIds[i] = (char *)soundHeap->Malloc(30);
			result = soundFile.readIdString(digitalMSId,digitalMusicIds[i],29);
			gosASSERT(result == NO_ERR);
			
			result = soundFile.readIdBoolean(digitalMSBId,digitalMusicLoopFlags[i]);
			gosASSERT(result == NO_ERR);

			result = soundFile.readIdFloat(digitalMSVId,digitalMusicVolume[i]);
			if (result != NO_ERR)
				digitalMusicVolume[i] = 1.0f;
		}	
		
		soundFile.close();
		
		for (int i=0;i<MAX_DIGITAL_SAMPLES+4;i++)
		{
			gosAudio_AllocateChannelSliders(i,gosAudio_Volume | gosAudio_Panning);
		}
	}
	
	digitalMasterVolume = float(DigitalMasterVolume) / 256.0f;
	SFXVolume = float(sfxVolume) / 256.0f;
	musicVolume = float(MusicVolume) / 256.0f;
	radioVolume = float(RadioVolume) / 256.0f;
	bettyVolume = float(BettyVolume) / 256.0f;

	stream1Id = stream2Id = 0;

	return(NO_ERR);
}

//---------------------------------------------------------------------------
// Finds the "fmt " and "data" chunks of a wave file in memory. The sizes in the file are not trusted.
static bool wave_ParseWaveMemory(MemoryPtr wave, unsigned long waveSize, MC2_WAVEFORMATEX* format, MemoryPtr* samples, DWORD* samplesSize)
{
	const unsigned long chunkHeader = 8;
	bool gotFormat = false;

	if (!wave || (waveSize < 12) || memcmp(wave,"RIFF",4) || memcmp(wave + 8,"WAVE",4))
		return false;

	unsigned long pos = 12;
	while (pos + chunkHeader <= waveSize)
	{
		DWORD length;
		memcpy(&length,wave + pos + 4,sizeof(length));
		const MemoryPtr chunk = wave + pos + chunkHeader;
		const unsigned long left = waveSize - pos - chunkHeader;

		if (!gotFormat && (memcmp(wave + pos,"fmt ",4) == 0))
		{
			if ((length < sizeof(MC2_WAVEFORMATEX)) || (left < sizeof(MC2_WAVEFORMATEX)))
				return false;
			memcpy(format,chunk,sizeof(MC2_WAVEFORMATEX));
			gotFormat = true;
		}
		else if (memcmp(wave + pos,"data",4) == 0)
		{
			*samples = chunk;
			*samplesSize = (length < left) ? length : (DWORD)left;
			return gotFormat && (*samplesSize > 0);
		}

		if (length >= left)
			break;
		pos += chunkHeader + length + (length & 1);
	}

	return false;
}

//---------------------------------------------------------------------------
HGOSAUDIO SoundSystem::createWaveResource (MemoryPtr wave, unsigned long waveSize)
{
	HGOSAUDIO handle = NULL;

	MC2_WAVEFORMATEX waveFormat;
	MemoryPtr samples = NULL;
	DWORD length = 0;
	if (!wave_ParseWaveMemory(wave,waveSize,&waveFormat,&samples,&length) || (waveFormat.nChannels == 0))
	{
		SPEW(("AUDIO", "Damaged sound\n"));
		return NULL;
	}

	//--------------------------------------------------------------------
	// Hand GOS sound the data it needs to create the resource Handle
	const int bitsPerSample = waveFormat.nBlockAlign / waveFormat.nChannels * 8;
	if ((waveFormat.wFormatTag == 1) && ((bitsPerSample == 8) || (bitsPerSample == 16)))
	{
		gosAudio_Format soundFormat;
		soundFormat.wFormatTag = 1;				//PCM
		soundFormat.nChannels = waveFormat.nChannels;
		soundFormat.nSamplesPerSec = waveFormat.nSamplesPerSec;
		soundFormat.nAvgBytesPerSec = waveFormat.nAvgBytesPerSec;
		soundFormat.nBlockAlign = waveFormat.nBlockAlign;
		soundFormat.wBitsPerSample = bitsPerSample;
		soundFormat.cbSize = 0;

		gosAudio_CreateResource(&handle,gosAudio_UserMemory, NULL, &soundFormat,samples,length);
	}
	else
	{
		// Not plain PCM, playing it as such would be noise.
		gosAudio_CreateResource(&handle,gosAudio_UserMemoryDecode, NULL, NULL,wave,waveSize);
	}

	return handle;
}

//---------------------------------------------------------------------------
void SoundSystem::preloadSoundBite (long soundId)
{
	long result = soundDataFile->seekPacket(soundId);
	if (result != NO_ERR)
		return;
		
	//-------------------------------------------------------------
	// If there is a packet in this spot, load it.
	// First, check if there is enough room in the sound heap
	// and if not, free up any samples whose cache status says dump.
	unsigned long packetSize = soundDataFile->getPacketSize();
	if (packetSize > 0)
	{
		SoundBite *thisSoundBite = (SoundBite *)(&(sounds[soundId]));
		thisSoundBite->resourceHandle = 0;
			
		if (thisSoundBite->biteSize == 0 || thisSoundBite->biteData == NULL)
		{
			thisSoundBite->biteSize = packetSize;
			thisSoundBite->biteData = (MemoryPtr)soundHeap->Malloc(packetSize);
			if (!thisSoundBite->biteData)
				return;
		}
		
		if (soundDataFile->readPacket(soundId,thisSoundBite->biteData))
			thisSoundBite->resourceHandle = createWaveResource(thisSoundBite->biteData,packetSize);
	}
}

//---------------------------------------------------------------------------
void SoundSystem::update (void)
{
	if (useSound && (isRaining != oldRaining))
	{
		//Play the isRaining SoundEffect at the soundEffect level in a loop.
		if (isRaining && (isRaining < numSoundBites))
		{
			long ourChannel = FIRE_CHANNEL;
	
			gosAudio_SetChannelSlider(ourChannel,gosAudio_Panning, 0.0);
			float vol = sounds[isRaining].volume;
			gosAudio_SetChannelSlider(ourChannel,gosAudio_Volume, (digitalMasterVolume * vol * SFXVolume));
			channelSampleId[ourChannel] = isRaining;
			channelInUse[ourChannel] = TRUE;
			fadeDown[ourChannel] = FALSE;
				
			if (sounds[isRaining].biteData)
			{
				gosAudio_AssignResourceToChannel( ourChannel, sounds[isRaining].resourceHandle );
				gosAudio_SetChannelPlayMode( ourChannel, gosAudio_Loop );
			}
			
			oldRaining = isRaining;
		}
		else
		{
			//Stop the sound Effect by fading it to zero!
			oldRaining = isRaining;
			gosAudio_PlayMode sampleStatus = gosAudio_GetChannelPlayMode(FIRE_CHANNEL);
			if ( sampleStatus == gosAudio_PlayOnce || sampleStatus == gosAudio_Loop )
			{
				fadeDown[FIRE_CHANNEL] = TRUE;
			}
		}
 	}
	
	if (useSound && bettySoundBite)
	{
		//---------------------------------------------------
		// Check if betty is done.  If so, whack the memory
		gosAudio_PlayMode sampleStatus = gosAudio_GetChannelPlayMode(BETTY_CHANNEL);
		if (sampleStatus != gosAudio_PlayOnce)
		{
			gosAudio_DestroyResource(&bettyHandle);
			soundHeap->Free(bettySoundBite);
			bettySoundBite = NULL;
		}
	}
	
	if (useSound && supportSoundBite)
	{
		//---------------------------------------------------
		// Check if betty is done.  If so, whack the memory
		gosAudio_PlayMode sampleStatus = gosAudio_GetChannelPlayMode(SUPPORT_CHANNEL);
		if (sampleStatus != gosAudio_PlayOnce)
		{
			gosAudio_DestroyResource(&supportHandle);
			soundHeap->Free(supportSoundBite);
			supportSoundBite = NULL;
		}
	}
	
	if (useSound && stream3Handle)
	{
		gosAudio_PlayMode sampleStatus = gosAudio_GetChannelPlayMode(STREAM3CHANNEL);
		if (!stream3Active && (sampleStatus != gosAudio_PlayOnce))
		{
			stream3Active = true;
			gosAudio_SetChannelPlayMode( STREAM3CHANNEL, gosAudio_PlayOnce );
		}
				
		sampleStatus = gosAudio_GetChannelPlayMode(STREAM3CHANNEL);
		if (stream3Active && (sampleStatus != gosAudio_PlayOnce) && (sampleStatus != gosAudio_Pause))
		{
			gosAudio_DestroyResource(&stream3Handle);
			stream3Handle = 0;
			stream3Active = false;
		}
	}
	
	if ((largestSensorContact > -1) && (sensorBeepUpdateTime > MAX_SENSOR_UPDATE_TIME))
	{
		playDigitalSample(SENSOR2);
		sensorBeepUpdateTime = 0.0f;
	}

	//Start the music change we requested playing!!
	// This avoids the stupid sound bug of starting more then one stream per frame!!
	if (stream1Handle && !stream1Active)
	{
		stream1Active = true;
		gosAudio_SetChannelPlayMode( STREAM1CHANNEL, digitalMusicLoopFlags[stream1Id] ? gosAudio_Loop : gosAudio_PlayOnce);
	}

	if (stream2Handle && !stream2Active)
	{
		stream2Active = true;
		gosAudio_SetChannelPlayMode( STREAM2CHANNEL, digitalMusicLoopFlags[stream2Id] ? gosAudio_Loop : gosAudio_PlayOnce);
	}

 	if (useMusic && (stream1Active || stream2Active))
	{
		if (stream1Active && (stream1Time != 0.0))
		{
			if (stream1Time < 0.0)
			{
				//------------------------------------------
				// We are fading Down.
				stream1Time += frameLength;
				if (stream1Time >= 0.0)
				{
					stream1Time = 0.0;
					if (stream1Handle) 
						gosAudio_DestroyResource(&stream1Handle);
					stream1Handle = NULL;
					stream1Active = FALSE;
				}
				else
				{
					gosAudio_SetChannelSlider(STREAM1CHANNEL, gosAudio_Volume, getStreamVolume(stream1Id,stream1Time));
				}
			}
			else if (stream1Time > 0.0)
			{
				//------------------------------------------
				// We are fading Up.
				stream1Time -= frameLength;
				if (stream1Time <= 0.0)
				{
					stream1Time = 0.0;
					gosAudio_SetChannelSlider(STREAM1CHANNEL, gosAudio_Volume, getStreamVolume(stream1Id,stream1Time));
				}
				else
				{
					gosAudio_SetChannelSlider(STREAM1CHANNEL, gosAudio_Volume, getStreamVolume(stream1Id,stream1Time));
				}
			}
		}
			
		if (stream2Active && (stream2Time != 0.0))
		{
			if (stream2Time < 0.0)
			{
				//------------------------------------------
				// We are fading Down.
				stream2Time += frameLength;
				if (stream2Time >= 0.0)
				{
					stream2Time = 0.0;
					if (stream2Handle) 
						gosAudio_DestroyResource(&stream2Handle);
					stream2Handle = NULL;
					stream2Active = FALSE;
				}
				else
				{
					gosAudio_SetChannelSlider(STREAM2CHANNEL, gosAudio_Volume, getStreamVolume(stream2Id,stream2Time));
				}
			}
			else if (stream2Time > 0.0)
			{
				//------------------------------------------
				// We are fading Up.
				stream2Time -= frameLength;
				if (stream2Time <= 0.0)
				{
					stream2Time = 0.0;
					gosAudio_SetChannelSlider(STREAM2CHANNEL, gosAudio_Volume, getStreamVolume(stream2Id,stream2Time));
				}
				else
				{
					gosAudio_SetChannelSlider(STREAM2CHANNEL, gosAudio_Volume, getStreamVolume(stream2Id,stream2Time));
				}
			}
		}
			
		if (stream1Active && stream1Handle && (gosAudio_GetChannelPlayMode(STREAM1CHANNEL) == gosAudio_Stop))
		{
			if (stream1Handle) 
				gosAudio_DestroyResource(&stream1Handle);
				
			stream1Handle = NULL;
			stream1Time = 0.0;
			stream1Active = FALSE;
		}
		
		if (stream2Active && stream2Handle && (gosAudio_GetChannelPlayMode(STREAM2CHANNEL) == gosAudio_Stop))
		{
			if (stream2Handle) 
				gosAudio_DestroyResource(&stream2Handle);
				
			stream2Handle = NULL;
		 	stream2Time = 0.0;
		 	stream2Active = FALSE;
		}

		if (!stream1Active && !stream2Active)
			currentMusicId = -1;
	}

	if (useSound)
	{
		//-----------------------------------------------
		// Check all samples to see if one should end.
		for (long i=0;i<MAX_DIGITAL_SAMPLES;i++)
		{
			gosAudio_PlayMode sampleStatus = gosAudio_GetChannelPlayMode(i);
			// The rain is a loop. It never faded away when only sounds played once were looked at here.
			if ((sampleStatus == gosAudio_PlayOnce) || (sampleStatus == gosAudio_Loop))
			{
				if (fadeDown[i])
				{
					float vol;
					gosAudio_GetChannelSlider(i, gosAudio_Volume, &vol);
					if (vol <= 0.1f)
						vol = 0.1f;

					gosAudio_SetChannelSlider(i, gosAudio_Volume, vol-0.1f);
					gosAudio_GetChannelSlider(i, gosAudio_Volume, &vol);
					if (vol == 0.0f)
					{
						fadeDown[i] = FALSE;
						gosAudio_SetChannelPlayMode(i, gosAudio_Stop);
					}
				}
			}
			else
			{
				fadeDown[i] = FALSE;
				channelSampleId[i] = -1;
				channelInUse[i] = FALSE;
			}
		}
	}

	if (!gamePaused)
		sensorBeepUpdateTime += frameLength;
}

//---------------------------------------------------------------------------
// How loud a tune is at this point of its fade (see startFadeDown for the time).
float SoundSystem::getStreamVolume (long musicId, float fadeTime)
{
	float volLevel = 1.0f;
	if ((fadeTime != 0.0f) && (streamFadeDownTime > 0.0f))
	{
		volLevel = fabs(fadeTime) / streamFadeDownTime;
		if (volLevel > 1.0f)
			volLevel = 1.0f;

		if (fadeTime > 0.0f)
			volLevel = 1.0f - volLevel;
	}

	// During a cross fade the old tune keeps its own volume.
	return digitalMasterVolume * volLevel * musicVolume * digitalMusicVolume[musicId];
}

//---------------------------------------------------------------------------
// The time of a stream is what is left of its fade: above zero while it gets louder, below zero while
// it gets quieter. Returns the time to fade down from where the stream is now, without a jump.
float SoundSystem::startFadeDown (float fadeTime)
{
	if (fadeTime < 0.0f)
		return fadeTime;			//Already on its way.

	// Zero would mean it is not fading, and the stream would never end.
	fadeTime -= streamFadeDownTime;
	return (fadeTime < -0.001f) ? fadeTime : -0.001f;
}

//---------------------------------------------------------------------------
void SoundSystem::updateMusicVolume (void)
{
	if (stream1Handle)
		gosAudio_SetChannelSlider(STREAM1CHANNEL, gosAudio_Volume, getStreamVolume(stream1Id,stream1Time));
	if (stream2Handle)
		gosAudio_SetChannelSlider(STREAM2CHANNEL, gosAudio_Volume, getStreamVolume(stream2Id,stream2Time));
}

//---------------------------------------------------------------------------
// The sound system opens streamed files itself, so they have to be on disk (in whatever case).
bool SoundSystem::findStreamFile (const char *streamName, char *path, long pathSize)
{
	FullPathFileName digitalStream;
	digitalStream.init(soundPath,streamName,".wav");
	return resolvePathCase((const char *)digitalStream,path,pathSize);
}

//---------------------------------------------------------------------------
long SoundSystem::playDigitalMusic (long musicId)
{
	//-------------------------------------------------------------------
	// Make sure we have a real music filename.
	if (useMusic)
	{
		if ((musicId >= 0) && (musicId < numDMS) && (strncmp(digitalMusicIds[musicId],"NONE",4) != 0))
		{
			if (musicId == currentMusicId)
				return(-1);
				
			if (useSound)
			{
				//---------------------------------------------------------------------------------------------
				// Just start tune.  No fade necessary.  Set fadeTime to 0.0 to tell update to leave it alone.
				// Use Stream1 by default.
				char digitalStream[1024];

				//---------------------------------------------
				// Gotta check if music file is there
				// new sound system can't handle it if its not.
				if (findStreamFile(digitalMusicIds[musicId],digitalStream,sizeof(digitalStream)))
				{
					if (!stream1Active && !stream2Active)
					{
						if (stream1Handle)
						{
							gosAudio_DestroyResource(&stream1Handle);
							stream1Handle = 0;
						}
							
						gosAudio_CreateResource(&stream1Handle, gosAudio_StreamedFile, digitalStream);
						
						stream1Time = streamFadeDownTime;
						
						gosAudio_SetChannelSlider( STREAM1CHANNEL, gosAudio_Volume, 0.0f );
						gosAudio_SetChannelSlider( STREAM1CHANNEL, gosAudio_Panning,0.0f );
						gosAudio_AssignResourceToChannel( STREAM1CHANNEL, stream1Handle );

						currentMusicId = musicId;
						stream1Id = musicId;
					}
					else if (!stream2Active)
					{
						if (stream2Handle)
						{
							gosAudio_DestroyResource( &stream2Handle );
							stream2Handle = 0;
						}
							
						gosAudio_CreateResource( &stream2Handle, gosAudio_StreamedFile, digitalStream );
						
						//Need to check if stream1 ever got all the way faded up!
						stream1Time = startFadeDown(stream1Time);

						stream2Time = streamFadeDownTime;
						
						gosAudio_SetChannelSlider( STREAM2CHANNEL, gosAudio_Volume, 0.0f );
						gosAudio_SetChannelSlider( STREAM2CHANNEL, gosAudio_Panning,0.0f );
						gosAudio_AssignResourceToChannel( STREAM2CHANNEL, stream2Handle );
							
						currentMusicId = musicId;
						stream2Id = musicId;
					}
					else if (!stream1Active)
					{
						if (stream1Handle)
						{
							gosAudio_DestroyResource(&stream1Handle);
							stream1Handle = 0;
						}
							
						gosAudio_CreateResource(&stream1Handle, gosAudio_StreamedFile, digitalStream);
						
						stream1Time = streamFadeDownTime;

						//Need to check if stream2 ever got all the way faded up!
						stream2Time = startFadeDown(stream2Time);

						gosAudio_SetChannelSlider( STREAM1CHANNEL, gosAudio_Volume, 0.0f );
						gosAudio_SetChannelSlider( STREAM1CHANNEL, gosAudio_Panning,0.0f );
						gosAudio_AssignResourceToChannel( STREAM1CHANNEL, stream1Handle );
							
						currentMusicId = musicId;
						stream1Id = musicId;
					}
					else
					{
						return(-1);
					}
				}
			}
		}
	}

	return(NO_ERR);
}

//---------------------------------------------------------------------------
long SoundSystem::playDigitalStream (const char *streamName)
{
	//-------------------------------------------------------------------
	// Make sure we have a real music filename.
	if (useSound)
	{
		char actualName[1024];
		_splitpath(streamName,NULL,NULL,actualName,NULL);

		//---------------------------------------------------------------------------------------------
		// Just start tune.  No fade necessary.  Set fadeTime to 0.0 to tell update to leave it alone.
		// Use Stream1 by default.
		char digitalStream[1024];

		//---------------------------------------------
		// Gotta check if music file is there
		// new sound system can't handle it if its not.
		if (findStreamFile(actualName,digitalStream,sizeof(digitalStream)))
		{
			if (!stream3Active)
			{
				if (stream3Handle)
				{
					gosAudio_DestroyResource(&stream3Handle);
					stream3Handle = 0;
				}
						
				gosAudio_CreateResource(&stream3Handle, gosAudio_StreamedFile, digitalStream);
				
				stream3Active = false;
				if (!stream3Handle)
					return(-1);			//A movie then uses its own sound track.
				
				gosAudio_AssignResourceToChannel( STREAM3CHANNEL, stream3Handle );
				gosAudio_SetChannelSlider( STREAM3CHANNEL,gosAudio_Volume, digitalMasterVolume * bettyVolume );
				gosAudio_SetChannelSlider( STREAM3CHANNEL, gosAudio_Panning,0.0f );
			}
			else
			{
				return(-1);
			}
		} else {
            return (-1); // sebi:
        }

	}

	return(NO_ERR);
}

//---------------------------------------------------------------------------
long SoundSystem::playBettySample (unsigned long bettySampleId)
{
	if (useSound && (bettySoundBite == NULL))	//Playing Betty takes precedence
	{

		if (bettySampleId >= numBettySamples)
			return(-1);
			
		long ourChannel = BETTY_CHANNEL;
	
		gosAudio_SetChannelSlider( ourChannel, gosAudio_Panning, 0.0f );
		float vol = 1.0;
		gosAudio_SetChannelSlider( ourChannel, gosAudio_Volume, digitalMasterVolume * vol * bettyVolume );
		gosAudio_SetChannelSlider( RADIO_CHANNEL, gosAudio_Volume, digitalMasterVolume * vol * radioVolume * 0.5f ); 
		lastBettyId = bettySampleId;
		channelInUse[ourChannel] = TRUE;


		long result = bettyDataFile->seekPacket(bettySampleId);
		if (result != NO_ERR)
			return(-1);
			
		long bettySize = bettyDataFile->getPacketSize();
		if (bettySize <= 0)
			return(-1);
		bettySoundBite = (MemoryPtr)soundHeap->Malloc(bettySize);
		gosASSERT(bettySoundBite != NULL);
		
		if (bettyDataFile->readPacket(bettySampleId,bettySoundBite))
			bettyHandle = createWaveResource(bettySoundBite,bettySize);
		if (!bettyHandle)
		{
			soundHeap->Free(bettySoundBite);
			bettySoundBite = NULL;
			return(-1);
		}

		gosAudio_AssignResourceToChannel( ourChannel, bettyHandle );
		gosAudio_SetChannelPlayMode(ourChannel, gosAudio_PlayOnce);
			
		return(BETTY_CHANNEL);
	}

	return(-1);
}

//---------------------------------------------------------------------------
long SoundSystem::playSupportSample (unsigned long supportSampleId, const char* fileName)
{
	if (useSound && (supportSoundBite == NULL))		//Playing Support takes precedence
	{
		if (!fileName)
		{
			if (supportSampleId >= numSupportSamples)
				return(-1);
		}
			
		long ourChannel = SUPPORT_CHANNEL;
		
		if (fileName) 
		{
			playDigitalStream(fileName);
			return (STREAM3CHANNEL);
		}

		gosAudio_SetChannelSlider( ourChannel, gosAudio_Panning, 0.0f );
		float vol = 1.0;
		gosAudio_SetChannelSlider( ourChannel, gosAudio_Volume, digitalMasterVolume * vol * bettyVolume );
		lastSupportId = supportSampleId;
		channelInUse[ourChannel] = TRUE;

		long result = supportDataFile->seekPacket(supportSampleId);
		if (result != NO_ERR)
			return(-1);
		long supportSize = supportDataFile->getPacketSize();
		if (supportSize <= 0)
			return(-1);      //Sound Bite does NOT exist!! 

		supportSoundBite = (MemoryPtr)soundHeap->Malloc(supportSize);
		gosASSERT(supportSoundBite != NULL);
		
		if (supportDataFile->readPacket(supportSampleId,supportSoundBite))
			supportHandle = createWaveResource(supportSoundBite,supportSize);
		if (!supportHandle)
		{
			soundHeap->Free(supportSoundBite);
			supportSoundBite = NULL;
			return(-1);
		}

		gosAudio_AssignResourceToChannel( ourChannel, supportHandle );
		gosAudio_SetChannelPlayMode(ourChannel, gosAudio_PlayOnce);
			
		return(SUPPORT_CHANNEL);
	}

	return(-1);
}

//---------------------------------------------------------------------------
bool SoundSystem::isPlayingSample (long sampleId)
{
	for (long i=0;i<MAX_DIGITAL_SAMPLES;i++)
	{
		if (sampleId == channelSampleId[i])
			return TRUE;
	}

	return FALSE;
}

//---------------------------------------------------------------------------
bool SoundSystem::isChannelPlaying (long channelId)
{
	if ((channelId < 0) || (channelId > MAX_DIGITAL_SAMPLES))
		return(FALSE);
		
	gosAudio_PlayMode sampleStatus = gosAudio_GetChannelPlayMode(channelId);
	if (sampleStatus == gosAudio_PlayOnce || sampleStatus == gosAudio_Loop)
		return(TRUE);

	return FALSE;
}

//---------------------------------------------------------------------------
bool SoundSystem::isPlayingVoiceOver (void)
{
	if (stream3Handle)
		return true;

	return false;
}

//---------------------------------------------------------------------------
bool SoundSystem::isDigitalMusicPlaying (void)
{
	if (stream2Handle || stream1Handle)
		return true;

	return false;
}

//---------------------------------------------------------------------------
long SoundSystem::findOpenChannel (long start, long end)
{
	long channel = start;
	
	while (channelInUse[channel] && (channel < end))
		channel++;
		
	if (channel == end)
		return(-1);
		
	return(channel);
}	

//---------------------------------------------------------------------------
long SoundSystem::playDigitalSample (unsigned long sampleId, Stuff::Vector3D pos, bool allowDupes)
{
	if ((useSound && allowDupes) || (!isPlayingSample(sampleId) && !allowDupes))
	{
		if (sampleId >= numSoundBites)
			return(-1);
			
		long ourChannel = findOpenChannel(1,SUPPORT_CHANNEL);
	
		if (ourChannel != -1)
		{
			float distanceVolume = 1.0f;
			float panVolume = 0.0f;
			Stuff::Vector3D listener;
			float listenerRotation = 0.0f;
			if ((pos.z != -9999.0f) && getListener(listener,listenerRotation))
			{
				Stuff::Vector3D distance;
				distance.Subtract(listener,pos);
				float dist = distance.GetApproximateLength();
				if (dist < FALLOFF_DISTANCE)
					distanceVolume = (FALLOFF_DISTANCE - dist) / FALLOFF_DISTANCE;
				else
					return -1;		//Do not play sound.  TOO far away!!

				//Figure out where in stereo field to play.
				panVolume = stereoPan(distance,listenerRotation,FALLOFF_DISTANCE * 0.5f);
			}

			float vol = sounds[sampleId].volume * distanceVolume;
			if (vol > 1.0f)
				vol = 1.0f;
			else if (vol <= 0.0f)		//No VOlume.  DON't PLAY!
				return -1;

			gosAudio_SetChannelSlider(ourChannel,gosAudio_Panning, panVolume);
			gosAudio_SetChannelSlider(ourChannel,gosAudio_Volume, (digitalMasterVolume * vol * SFXVolume)) ;
			channelSampleId[ourChannel] = sampleId;
			channelInUse[ourChannel] = TRUE;
				
			if (sounds[sampleId].biteData && sounds[sampleId].resourceHandle)
			{
				gosAudio_AssignResourceToChannel( ourChannel, sounds[sampleId].resourceHandle );
				gosAudio_SetChannelPlayMode(ourChannel, gosAudio_PlayOnce);
			}
			
			return(ourChannel);
		}
	}

	return(-1);
}

//---------------------------------------------------------------------------
void SoundSystem::stopDigitalSample (unsigned long sampleHandleNumber)
{
	if (useSound)
	{
		gosAudio_PlayMode
			sampleStatus = gosAudio_GetChannelPlayMode(sampleHandleNumber);
		if ( sampleStatus == gosAudio_PlayOnce || sampleStatus == gosAudio_Loop )
		{
			fadeDown[sampleHandleNumber] = TRUE;
		}
	}
}

//---------------------------------------------------------------------------
void SoundSystem::stopDigitalMusic (void)
{
	if (useSound && useMusic)
	{
		if (stream1Active && stream1Handle)
		{
			if (stream1Handle) 
				gosAudio_DestroyResource(&stream1Handle);
				
			stream1Handle = NULL;
			stream1Time = 0.0;
			stream1Active = FALSE;
		}
		
		if (stream2Active && stream2Handle)
		{
			if (stream2Handle) 
				gosAudio_DestroyResource(&stream2Handle);
				
			stream2Handle = NULL;
		 	stream2Time = 0.0;
		 	stream2Active = FALSE;
		}

		currentMusicId = -1;
	}
}	

//---------------------------------------------------------------------------
void SoundSystem::stopSupportSample (void)
{
	if (stream3Handle)
	{
		gosAudio_DestroyResource(&stream3Handle);
		stream3Handle = 0;
		stream3Active = false;
	}
}

//---------------------------------------------------------------------------
void SoundSystem::pauseSupportSample (bool pauseState)
{
	if (stream3Handle)
		gosAudio_SetChannelPlayMode(STREAM3CHANNEL, pauseState ? gosAudio_Pause : gosAudio_Continue);
}

//---------------------------------------------------------------------------
void SoundSystem::stopBettySample (void)
{
	if (bettyHandle)
	{
			gosAudio_SetChannelPlayMode(BETTY_CHANNEL, gosAudio_Stop);
			gosAudio_DestroyResource(&bettyHandle);
			soundHeap->Free(bettySoundBite);
			bettySoundBite = NULL;
			bettyHandle = NULL;


	}
}


//---------------------------------------------------------------------------
void SoundSystem::setDigitalMasterVolume (byte volume)
{
	if (useSound)
	{
		DigitalMasterVolume = volume;
		digitalMasterVolume = float(DigitalMasterVolume) / 256.0f;
		updateMusicVolume();
		updateRainVolume();
	}
}

//---------------------------------------------------------------------------
long SoundSystem::getDigitalMasterVolume (void)
{
	if (useSound)
	{
		return DigitalMasterVolume;
	}
	
	return(0);
}	

//---------------------------------------------------------------------------
void SoundSystem::setSFXVolume(unsigned char volume)
{
	if (useSound)
	{
		sfxVolume = volume;
		SFXVolume = float(sfxVolume) / 256.0f;
		updateRainVolume();
	}
}

//---------------------------------------------------------------------------
// The rain plays as long as it rains, unlike the other effects.
void SoundSystem::updateRainVolume (void)
{
	if (sounds && oldRaining && (oldRaining < numSoundBites) && !fadeDown[FIRE_CHANNEL])
		gosAudio_SetChannelSlider(FIRE_CHANNEL, gosAudio_Volume, digitalMasterVolume * sounds[oldRaining].volume * SFXVolume);
}

//---------------------------------------------------------------------------
unsigned char SoundSystem::getSFXVolume(void)
{
	if (useSound)
	{
		return sfxVolume;
	}
	
	return(0);
}	

//---------------------------------------------------------------------------
void SoundSystem::setRadioVolume(unsigned char volume)
{
	if (useSound)
	{
		RadioVolume = volume;
		radioVolume = float(RadioVolume) / 256.0f;
	}
}

//---------------------------------------------------------------------------
unsigned char SoundSystem::getRadioVolume(void)
{
	if (useSound)
	{
		return RadioVolume;
	}
	
	return(0);
}	

//---------------------------------------------------------------------------
void SoundSystem::setMusicVolume(unsigned char volume)
{
	if (useSound)
	{
		MusicVolume = volume;
		musicVolume = float(MusicVolume) / 256.0f;
		updateMusicVolume();
	}
}

//---------------------------------------------------------------------------
unsigned char SoundSystem::getMusicVolume(void)
{
	if (useSound)
	{
		return MusicVolume;
	}
	
	return(0);
}	

//---------------------------------------------------------------------------
void SoundSystem::setBettyVolume(unsigned char volume)
{
	if (useSound)
	{
		BettyVolume = volume;
		bettyVolume = float(BettyVolume) / 256.0f;
	}
}

//---------------------------------------------------------------------------
unsigned char SoundSystem::getBettyVolume(void)
{
	if (useSound)
	{
		return BettyVolume;
	}
	
	return(0);
}	

//---------------------------------------------------------------------------
void SoundSystem::stopABLMusic (void)
{
	stopDigitalMusic();
}	

//---------------------------------------------------------------------------
void SoundSystem::playABLSFX (long sfxId)
{
	playDigitalSample(sfxId);
}	

//---------------------------------------------------------------------------
void SoundSystem::playABLDigitalMusic (long musicId)
{
//	PAUSE(("Switching to Tune %d.  Playing Tune %d.",musicId,currentMusicId));
	playDigitalMusic(musicId);
}	

//---------------------------------------------------------------------------
