/****************************************************************************
 *
 * Copyright 2024 Samsung Electronics All Rights Reserved.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing,
 * software distributed under the License is distributed on an
 * "AS IS" BASIS, WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND,
 * either express or implied. See the License for the specific
 * language governing permissions and limitations under the License.
 *
 ****************************************************************************/

//***************************************************************************
// Included Files
//***************************************************************************

#include <tinyara/config.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <limits.h>
#include <errno.h>
#include <unistd.h>
#include <tinyara/clock.h>
#include <media/MediaPlayer.h>
#include <media/FileInputDataSource.h>
#include <media/MediaRecorder.h>
#include <media/MediaRecorderObserverInterface.h>
#include <media/BufferOutputDataSource.h>
#include <media/voice/SpeechDetector.h>
#include <media/FocusManager.h>
#include <media/stream_info.h>
#include <memory>
#include <utility>

using namespace std;
using namespace media;
using namespace media::stream;
using namespace media::voice;

static const char *filePath = "/tmp/record.pcm";
static const char *referencePath = "/res/wakerec/0384.mp3";

static uint32_t nowTick()
{
	return static_cast<uint32_t>(clock_systimer());
}

static unsigned int ticksToMs(uint32_t ticks)
{
	return TICK2MSEC(ticks);
}

static void waitUntil(uint32_t startTick, unsigned int delayMs)
{
	unsigned int elapsedMs = ticksToMs(nowTick() - startTick);
	while (elapsedMs < delayMs) {
		usleep((delayMs - elapsedMs) * 1000);
		elapsedMs = ticksToMs(nowTick() - startTick);
	}
}

static bool parseDelay(const char *value, unsigned int &delayMs)
{
	char *end;
	errno = 0;
	const long ms = strtol(value, &end, 10);
	if (errno || end == value || *end || ms < 0 || ms > INT_MAX / 1000) {
		return false;
	}
	delayMs = static_cast<unsigned int>(ms);
	return true;
}

class WakeRec : public MediaRecorderObserverInterface, public enable_shared_from_this<WakeRec>
{
public:
	int runTimedTest(int model, unsigned int stopMs, unsigned int recordMs)
	{
		if (mRunning.exchange(true)) {
			printf("[wakerec] a test is already running\n");
			return -1;
		}

		mSpeechDetector = SpeechDetector::instance();
		/* Initialize the detector to load the model for recording. */
		if (!mSpeechDetector->initKeywordDetect(16000, 1)) {
			printf("#### [SD] init failed.\n");
			mRunning.store(false);
			return -1;
		}
		if (!mSpeechDetector->changeKeywordModel(model)) {
			printf("#### [SD] model change failed.\n");
			finishTimedTest();
			return -1;
		}

		uint32_t playbackStartTick;
		if (!playTimedReference(stopMs, playbackStartTick) || !startRecord(playbackStartTick, recordMs)) {
			finishTimedTest();
			return -1;
		}
		return 0;
	}

private:
	MediaPlayer mp;
	MediaRecorder mr;
	shared_ptr<FocusRequest> mFocusRequest;
	SpeechDetector *mSpeechDetector = nullptr;
	FILE *fp = nullptr;
	std::atomic<bool> mRunning{false};

	void finishTimedTest()
	{
		mSpeechDetector->deinitKeywordDetect();
		mRunning.store(false);
	}

	void finishRecord()
	{
		mr.unprepare();
		mr.destroy();
		if (fp) {
			fclose(fp);
			fp = nullptr;
		}
		finishTimedTest();
	}

	void onRecordFinished(media::MediaRecorder &mediaRecorder) override
	{
		printf("##################################\n");
		printf("####      onRecordFinished    ####\n");
		printf("##################################\n");
		finishRecord();
	}

	void onRecordStopped(MediaRecorder& mediaRecorder, recorder_error_t errCode) override
	{
		printf("##################################\n");
		printf("####      onRecordStopped      ####\n");
		printf("##################################\n");
		finishRecord();
	}

	void onRecordBufferDataReached(MediaRecorder &mediaRecorder, shared_ptr<unsigned char> data, size_t size) override
	{
		if (!fp) {
			fp = fopen(filePath, "wb");
			if (!fp) {
				printf("#### [MR] file open failed: %s\n", filePath);
				return;
			}
		}

		size_t written = fwrite(data.get(), 1, size, fp);
		printf("#### [MR] size written to file: %lu bytes\n", static_cast<unsigned long>(written));
	}

	bool startRecord(uint32_t playbackStartTick, unsigned int recordMs)
	{
		media::recorder_result_t mret = mr.create();
		if (mret == media::RECORDER_OK) {
			printf("#### [MR] create succeeded.\n");
		} else {
			printf("#### [MR] create failed.\n");
			return false;
		}

		mret = mr.setDataSource(std::unique_ptr<media::stream::BufferOutputDataSource>(
			new media::stream::BufferOutputDataSource(1, 16000, media::AUDIO_FORMAT_TYPE_S16_LE)));
		if (mret == media::RECORDER_OK) {
			printf("#### [MR] setDataSource succeeded.\n");
		} else {
			printf("#### [MR] setDataSource failed.\n");
			mr.destroy();
			return false;
		}

		mret = mr.setObserver(shared_from_this());
		if (mret == media::RECORDER_OK) {
			printf("#### [MR] setObserver succeeded.\n");
		} else {
			printf("#### [MR] setObserver failed.\n");
			mr.destroy();
			return false;
		}

		if (mr.setDuration(7) == RECORDER_ERROR_NONE && mr.prepare() == RECORDER_ERROR_NONE) {
			printf("#### [MR] prepare succeeded.\n");
		} else {
			printf("#### [MR] prepare failed.\n");
			mr.destroy();
			return false;
		}

		waitUntil(playbackStartTick, recordMs);
		const uint32_t requestTick = nowTick();
		mret = mr.start();
		printf("[wakerec] record request: +%u ms (target %u ms), tick=%lu\n",
			ticksToMs(requestTick - playbackStartTick), recordMs, static_cast<unsigned long>(requestTick));
		if (mret != RECORDER_OK) {
			printf("#### [MR] start error!! ret : %d\n", mret);
			mr.unprepare();
			mr.destroy();
			return false;
		}
		printf("#### [MR] start succeeded.\n");
		return true;
	}

	bool playTimedReference(unsigned int stopMs, uint32_t &playbackStartTick)
	{
		auto streamInfo = requestPlaybackFocus();
		if (!streamInfo) {
			return false;
		}

		auto &focus = FocusManager::getFocusManager();
		const uint32_t focusStartTick = nowTick();
		while (focus.getStreamFocusState(streamInfo->id) != STREAM_FOCUS_STATE_ACQUIRED &&
			   ticksToMs(nowTick() - focusStartTick) < 1000) {
			usleep(1000);
		}

		bool prepared = false;
		bool stopped = false;
		if (focus.getStreamFocusState(streamInfo->id) == STREAM_FOCUS_STATE_ACQUIRED) {
			auto source = unique_ptr<FileInputDataSource>(new FileInputDataSource(referencePath));
			prepared = mp.setDataSource(std::move(source)) == PLAYER_OK && mp.prepare() == PLAYER_OK;
		}

		if (prepared && mp.start() == PLAYER_OK) {
			playbackStartTick = nowTick();
			waitUntil(playbackStartTick, stopMs);
			const uint32_t requestTick = nowTick();
			stopped = mp.stop() == PLAYER_OK;
			printf("[wakerec] playback start tick=%lu, stop request: +%u ms (target %u ms), tick=%lu\n",
				static_cast<unsigned long>(playbackStartTick), ticksToMs(requestTick - playbackStartTick),
				stopMs, static_cast<unsigned long>(requestTick));
		}

		if (prepared && mp.unprepare() != PLAYER_OK) {
			stopped = false;
		}
		focus.abandonFocus(mFocusRequest);
		mFocusRequest.reset();
		const bool destroyed = mp.destroy() == PLAYER_OK;
		if (!stopped || !destroyed) {
			printf("[wakerec] timed playback failed: %s\n", referencePath);
			return false;
		}
		return true;
	}

	shared_ptr<stream_info_t> requestPlaybackFocus()
	{
		if (mp.create() != PLAYER_OK) {
			printf("[wakerec] player create failed\n");
			return nullptr;
		}

		stream_info_t *info = nullptr;
		if (stream_info_create(STREAM_TYPE_MEDIA, &info) != 0) {
			printf("[wakerec] stream info create failed\n");
			mp.destroy();
			return nullptr;
		}
		auto streamInfo = std::shared_ptr<stream_info_t>(info, stream_info_destroy);
		FocusRequest::Builder builder;
		builder.setStreamInfo(streamInfo);
		mFocusRequest = builder.build();

		auto &focus = FocusManager::getFocusManager();
		if (mp.setStreamInfo(streamInfo) != PLAYER_OK ||
			focus.requestFocus(mFocusRequest) != FOCUS_REQUEST_SUCCESS) {
			printf("[wakerec] focus request failed\n");
			mFocusRequest.reset();
			mp.destroy();
			return nullptr;
		}
		return streamInfo;
	}
};

static shared_ptr<WakeRec> wakerecObj = make_shared<WakeRec>();
extern "C" {
int wakerec_main(int argc, char *argv[])
{
	printf("wakerec_main Entry\n");
	unsigned int stopMs = 20;
	unsigned int recordMs = 400;
	if (argc < 2 || argc > 4 ||
		(argc > 2 && !parseDelay(argv[2], stopMs)) ||
		(argc > 3 && !parseDelay(argv[3], recordMs)) ||
		recordMs < stopMs) {
		printf("Usage: wakerec <model> [stop_ms] [record_ms]\n");
		printf("model 0 is 'hi bixby' model 1 is 'bixby'\n");
		return -1;
	}

	return wakerecObj->runTimedTest(atoi(argv[1]), stopMs, recordMs);
}
}
