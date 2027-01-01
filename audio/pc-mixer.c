/*
 * pc-mixer CARD: the playback and capture levels of a PC's sound card (pc-audio.sh, at boot).
 *
 * The kernel leaves an HD Audio codec's outputs and capture inputs muted at their lowest step; on Linux
 * a sound server or alsactl raises them. Android's audio HAL sets only the master level and does not
 * unmute ALSA capture controls, so every output and capture switch goes on and every level to its top.
 *
 * A card with a DSP (SOF) has one more switch, on the path of its DMIC microphones, and the topology
 * leaves it off (on Linux the sound card's UCM boot sequence turns it on). The switch goes on, and the
 * topology sets that path's level itself, except on the Chromebook topologies whose DMIC gain starts at
 * 0 dB (#514), where it gets +12 dB.
 *
 * A SoundWire card (SOF with Realtek RT711 and RT1316, #162) starts with its amplifier's DAC switch off and
 * the headset microphone's capture switches off, and its Speaker and Headphone pins are switches of the
 * card (on Linux the sof-soundwire UCM profile turns them on). Those switches go on; the codecs' levels stay
 * as they come up. The amplifiers' RX Channel Select is set as the profile does. An SDCA RT1320 amplifier (#562: a
 * Surface Laptop 7 with Intel) has its output switches "OT23 L" and "OT23 R" instead of a DAC switch, and its
 * microphone function (the laptop's built-in microphones, #628) a "FU Capture Switch"; all three start off.
 *
 * An ASoC board (a Steam Deck's acp5x, #283: NAU8821 headset codec, two CS35L41 speaker amplifiers named
 * Left and Right) leaves each CS35L41's "AMP Enable" switch off, and the internal microphone's pin switch
 * is a control of the card too (the board's UCM profile turns them on). Those switches go on, and the rest of
 * that profile is set too (#434): each amplifier's DSP takes one channel (back to ASP, mono, when the DSP's
 * firmware did not load), and the internal microphone records while no headset is in.
 *
 * A display's sound (HDMI and DisplayPort, #283: a Steam Deck's monitor on USB-C) is made by an HD Audio
 * converter whose digital output stays disabled until the PCM's "IEC958 Playback Switch" is on: the HAL
 * opens the PCM and the frames advance, but the converter sends no audio to the display (on Linux alsactl
 * or the sound server turns the switch on). There is one switch for each display PCM, and every one goes on.
 * A Bay Trail or Cherry Trail SST card (#328) also gets the DSP's route switches and the levels of its ES8316, NAU88L24, RT5640, RT5645 or RT5650,
 * or the paths of a Xiaomi Mi Pad 2's RT5659 and its two TFA9890 speaker amplifiers (#579), or the record paths of a
 * Chromebook's MAX98090 (#749).
 * "pc-mixer CARD digital" sets only those switches, for the cards that have no analog output.
 * "pc-mixer CARD jacks" follows the microphone jacks of a codec whose capture has one source at a time (#342, #387),
 * and keeps such a codec on its internal microphone while no followed jack is in (#701),
 * the headphone jack of an RT5645 or RT5650, whose speaker goes off while headphones are in (#431), and the headset
 * jack of a Steam Deck, of an RT5645 or RT5650, of a Mi Pad 2's RT5659 or of a MAX98090, whose internal microphone goes
 * off while a headset is in (#548, #579, #749).
 * An HD Audio card whose internal microphone is a DMIC records at +12 dB instead of the top level (#517), and so does
 * the DMIC of a Chromebook's SOF card recorded through pipeline 4 (#514).
 * A Chromebook's DA7219 headset codec gets the paths of its UCM profile, which its reset leaves muted (#555), and a
 * CS42L42 its headphone mixer level, which its reset leaves at the mute step (#568). The SSM4567 speaker amplifiers of
 * an Intel AVS Chromebook get the levels of their UCM profile (#578), and so do the MAX98927 amplifiers, the RT5663
 * headset codec and the RT5514 microphone codec of a Kaby Lake Chromebook (#785: a Google Pixelbook, eve).
 */
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sound/asound.h>
#include <sound/tlv.h>
#include <tinyalsa/asoundlib.h>

static const char *const OUTPUTS[] = { "Master", "Speaker", "Headphone", "PCM", "Front", "Line Out", "Bass Speaker" };
static const char *const CAPTURES[] = { "", "Mic ", "Internal Mic ", "Headset Mic " };

static int touched;
static int hda_card;

/*
 * An HD Audio amplifier control reads and writes through the kernel's register cache, and the cache
 * skips the verb when the value it holds is the one asked for (regmap_update_bits_check in
 * snd_hdac_regmap_update_raw). When the hardware lost the value the cache still holds (#322: an ALC298's
 * speaker DAC at -95 dB while the control reads 127), writing the same value again does nothing.
 * Writing a value next to it first makes the cache change, and then the target goes out to the codec.
 * A level moves one step (a fraction of a dB), a switch flips for the length of two verbs.
 */
static int is_hda_card(unsigned card)
{
	char path[48];
	snprintf(path, sizeof path, "/proc/asound/card%u/codec#0", card);
	return access(path, F_OK) == 0;
}

static int neighbour_of(struct mixer_ctl *ctl, int value)
{
	if (mixer_ctl_get_type(ctl) == MIXER_CTL_TYPE_BOOL)
		return !value;
	return value > 0 ? value - 1 : value + 1;
}

static int is_amp_ctl(struct mixer_ctl *ctl)
{
	enum mixer_ctl_type type = mixer_ctl_get_type(ctl);
	return type == MIXER_CTL_TYPE_BOOL || type == MIXER_CTL_TYPE_INT;
}

static void write_values(struct mixer_ctl *ctl, int value)
{
	for (unsigned i = 0; i < mixer_ctl_get_num_values(ctl); i++)
		mixer_ctl_set_value(ctl, i, value);
}

static void set_value(struct mixer_ctl *ctl, const char *name, int value)
{
	if (hda_card && is_amp_ctl(ctl))
		write_values(ctl, neighbour_of(ctl, value));
	write_values(ctl, value);
	printf("%s = %d\n", name, value);
	touched++;
}

static void set_ctl(struct mixer_ctl *ctl, const char *name, int top)
{
	set_value(ctl, name, top ? mixer_ctl_get_range_max(ctl) : 1);
}

static void set_all(struct mixer *mixer, const char *name, int top)
{
	struct mixer_ctl *ctl = mixer_get_ctl_by_name(mixer, name);
	if (ctl)
		set_ctl(ctl, name, top);
}

static int ends_with(const char *name, const char *suffix)
{
	size_t n = strlen(name), s = strlen(suffix);
	return n >= s && !strcmp(name + n - s, suffix);
}

/*
 * A codec whose controls carry none of the usual names (a Dell with an amplifier of its own, #139) would
 * stay muted: every playback and capture switch goes on and every level to its top by suffix instead.
 * The beep generator stays as it is.
 */
static void set_by_suffix(struct mixer *mixer)
{
	for (unsigned i = 0; i < mixer_get_num_ctls(mixer); i++) {
		struct mixer_ctl *ctl = mixer_get_ctl(mixer, i);
		const char *name = mixer_ctl_get_name(ctl);
		enum mixer_ctl_type type = mixer_ctl_get_type(ctl);
		if (!name || strstr(name, "Beep"))
			continue;
		if (type == MIXER_CTL_TYPE_BOOL && (ends_with(name, "Playback Switch") || ends_with(name, "Capture Switch")))
			set_ctl(ctl, name, 0);
		else if (type == MIXER_CTL_TYPE_INT && (ends_with(name, "Playback Volume") || ends_with(name, "Capture Volume")))
			set_ctl(ctl, name, 1);
	}
}

static void set_digital(struct mixer *mixer)
{
	for (unsigned i = 0; i < mixer_get_num_ctls(mixer); i++) {
		struct mixer_ctl *ctl = mixer_get_ctl(mixer, i);
		const char *name = mixer_ctl_get_name(ctl);
		if (name && mixer_ctl_get_type(ctl) == MIXER_CTL_TYPE_BOOL && !strcmp(name, "IEC958 Playback Switch"))
			set_ctl(ctl, name, 0);
	}
}

static const char *const SOUNDWIRE_SWITCHES[] = {
	"Speaker Switch", "Headphone Switch", "Headset Mic Switch",
	" AMP Enable Switch", "Int Mic Switch",
	" DAC Switch", " DAC L Switch", " DAC R Switch", " FU0F Capture Switch", " FU1E Capture Switch",
	" OT23 L Switch", " OT23 R Switch", " FU Capture Switch",
};

static void set_soundwire(struct mixer *mixer)
{
	for (unsigned i = 0; i < mixer_get_num_ctls(mixer); i++) {
		struct mixer_ctl *ctl = mixer_get_ctl(mixer, i);
		const char *name = mixer_ctl_get_name(ctl);
		if (!name || mixer_ctl_get_type(ctl) != MIXER_CTL_TYPE_BOOL)
			continue;
		for (size_t j = 0; j < sizeof SOUNDWIRE_SWITCHES / sizeof *SOUNDWIRE_SWITCHES; j++)
			if (ends_with(name, SOUNDWIRE_SWITCHES[j]))
				set_ctl(ctl, name, 0);
	}
}

/*
 * The SoundWire amplifiers (RT1308, RT1316, RT1318, RT1320) pick the channel of the stream they play (the
 * sof-soundwire UCM profile's Speaker device does it): a single amplifier plays both channels (L,R), a pair plays
 * one channel each (L,L and R,R). Each amplifier's control carries its name prefix, "rt1316-1" or "rt1320-2", and
 * the pair is taken in name order. The prefixes need not start at 1: a BIOS that declares one RT1320 twice
 * leaves only "rt1320-2" (#562), still a single amplifier. The RT1308 names its choices without the comma. Only
 * prefixes of that form count: an I2S board's amplifiers keep the channels their machine driver gave them.
 */
#define MAX_AMPLIFIERS 2

static const char RX_CHANNEL_SELECT[] = " RX Channel Select";
static const char *const SINGLE_CHANNELS[][2] = { { "L,R", "LR" } };
static const char *const PAIR_CHANNELS[][2] = { { "L,L", "LL" }, { "R,R", "RR" } };

/* "rt1320-2 RX Channel Select": the select of an amplifier named "<codec>-<number>". */
static int is_amplifier_select(const char *name)
{
	size_t end = strlen(name), digits;
	if (!ends_with(name, RX_CHANNEL_SELECT))
		return 0;
	end -= strlen(RX_CHANNEL_SELECT);
	for (digits = 0; digits < end && name[end - digits - 1] >= '0' && name[end - digits - 1] <= '9'; digits++)
		;
	return digits > 0 && digits < end && name[end - digits - 1] == '-';
}

static int find_amplifier_selects(struct mixer *mixer, struct mixer_ctl **ctls)
{
	int count = 0;
	for (unsigned i = 0; i < mixer_get_num_ctls(mixer); i++) {
		struct mixer_ctl *ctl = mixer_get_ctl(mixer, i);
		const char *name = mixer_ctl_get_name(ctl);
		if (!name || mixer_ctl_get_type(ctl) != MIXER_CTL_TYPE_ENUM || !is_amplifier_select(name))
			continue;
		if (count == MAX_AMPLIFIERS)
			return -1;
		ctls[count++] = ctl;
	}
	if (count == MAX_AMPLIFIERS && strcmp(mixer_ctl_get_name(ctls[0]), mixer_ctl_get_name(ctls[1])) > 0) {
		struct mixer_ctl *first = ctls[1];
		ctls[1] = ctls[0];
		ctls[0] = first;
	}
	return count;
}

static void set_amplifier_channel(struct mixer_ctl *ctl, const char *const *choices)
{
	const char *name = mixer_ctl_get_name(ctl);
	for (int i = 0; i < 2; i++) {
		if (mixer_ctl_set_enum_by_string(ctl, choices[i]))
			continue;
		printf("%s = %s\n", name, choices[i]);
		touched++;
		return;
	}
}

static void set_amplifier_channels(struct mixer *mixer)
{
	struct mixer_ctl *ctls[MAX_AMPLIFIERS];
	int count = find_amplifier_selects(mixer, ctls);
	const char *const (*channels)[2] = count == MAX_AMPLIFIERS ? PAIR_CHANNELS : SINGLE_CHANNELS;
	for (int i = 0; i < count; i++)
		set_amplifier_channel(ctls[i], channels[i]);
}

static void set_bytes(struct mixer *mixer, const char *name, const unsigned char *bytes, size_t count)
{
	struct mixer_ctl *ctl = mixer_get_ctl_by_name(mixer, name);
	if (!ctl || mixer_ctl_get_type(ctl) != MIXER_CTL_TYPE_BYTE || mixer_ctl_set_array(ctl, bytes, count))
		return;
	printf("%s = %zu bytes\n", name, count);
	touched++;
}

static int is_card(struct mixer *mixer, const char *card)
{
	const char *name = mixer_get_name(mixer);
	return name && !strcmp(name, card);
}

static int has_ctl(struct mixer *mixer, const char *name)
{
	return mixer_get_ctl_by_name(mixer, name) != NULL;
}

/*
 * Switches that a jack turns on or off, as a UCM profile's two ConflictingDevice devices do: each switch is on while
 * the jack is in (plugged 1) or while it is out (plugged 0). The switches that go off are written first, as the
 * profile disables one device before it enables the other. With no jack control every switch goes on.
 */
struct jack_output {
	const char *name;
	int plugged;
};

struct jack_outputs {
	const char *jack;	/* the BOOL control of the jack */
	const struct jack_output *outputs;
	size_t count;
};

static int is_plugged(struct mixer_ctl *jack)
{
	return mixer_ctl_get_value(jack, 0) > 0;
}

static struct mixer_ctl *jack_ctl(struct mixer *mixer, const char *name)
{
	struct mixer_ctl *jack = mixer_get_ctl_by_name(mixer, name);
	return jack && mixer_ctl_get_type(jack) == MIXER_CTL_TYPE_BOOL ? jack : NULL;
}

/* plugged: 1 the jack is in, 0 it is out, -1 no jack to tell (every switch on). */
static void set_outputs(struct mixer *mixer, const struct jack_outputs *outputs, int plugged)
{
	for (int on = 0; on < 2; on++) {
		for (size_t i = 0; i < outputs->count; i++) {
			const struct jack_output *output = &outputs->outputs[i];
			struct mixer_ctl *ctl = mixer_get_ctl_by_name(mixer, output->name);
			int value = plugged < 0 || output->plugged == plugged;
			if (ctl && value == on)
				set_value(ctl, output->name, value);
		}
	}
}

static void set_jack_outputs(struct mixer *mixer, const struct jack_outputs *outputs)
{
	struct mixer_ctl *jack = jack_ctl(mixer, outputs->jack);
	set_outputs(mixer, outputs, jack ? is_plugged(jack) : -1);
}

/*
 * The Steam Deck's acp5x card (#434), as its UCM profile sets it (AMD/acp5x: acp5x.conf BootSequence, HiFi.conf
 * verb, Speaker and Mic devices), in the profile's order. Each CS35L41 plays the slot its DSP takes: "PCM Source"
 * on ASP played ASPRX1, the left channel, on both amplifiers, and the right channel was lost. The DSP's inputs
 * come first, then the preload that loads its firmware (cirrus/cs35l41-dsp1-spk-prot-vlv1776). The profile also
 * writes "Digital Playback Volume" at 252 first, past the control's top (alsa-lib clamps it), and then at 192: only
 * the 192 is kept. The microphones follow the headset jack (ACP5X_JACK), after the sequence.
 */
/* A control written by name: an enum takes its item, any other control its value. */
struct ctl_setting {
	const char *name;
	int value;
	const char *item;	/* NULL: the value is written */
};

static const struct ctl_setting ACP5X_SEQUENCE[] = {
	{ "Left Analog PCM Volume", 17, NULL }, { "Right Analog PCM Volume", 17, NULL },
	{ "Left Digital PCM Volume", 870, NULL }, { "Right Digital PCM Volume", 870, NULL },
	{ "Headphone Volume", 2, NULL }, { "Digital Playback Volume", 192, NULL },
	{ "Mic Volume", 252, NULL }, { "Frontend PGA Volume", 27, NULL },
	{ "ADC Phase Switch", 1, NULL },
	{ "Left PCM Source", 0, "DSP" }, { "Right PCM Source", 0, "DSP" },
	{ "Left DSP RX1 Source", 0, "ASPRX1" }, { "Right DSP RX1 Source", 0, "ASPRX2" },
	{ "Left DSP RX2 Source", 0, "ASPRX1" }, { "Right DSP RX2 Source", 0, "ASPRX2" },
	{ "Left DSP1 Preload Switch", 1, NULL }, { "Right DSP1 Preload Switch", 1, NULL },
};

/* The NAU8821's ADC biquad filter of the HiFi verb ("BIQ Coefficients"), set after "ADC Phase Switch". */
static const unsigned char ACP5X_BIQ[] = {
	0x03, 0x5a, 0x00, 0x06, 0xfc, 0xac, 0x00, 0x00, 0xfe, 0x58,
	0x00, 0x00, 0x03, 0x50, 0x00, 0x06, 0xfe, 0x58, 0x00, 0x08,
};

/*
 * The internal microphone and the headset's record one at a time (the profile's Mic and Headset devices,
 * ConflictingDevice, JackControl "Headset Mic Jack"). On the NAU8821 "DMIC Enable" switches the ADC's input to the
 * DMIC, so with it on a headset plugged in still recorded the internal microphone. The machine driver's jack
 * ("Headset Jack", snd_soc_card_jack_new_pins) has the "Headset Mic Jack" control, in only while a headset with a
 * microphone is in; plain headphones leave the internal microphone on.
 */
static const struct jack_output ACP5X_MIC_OUTPUTS[] = {
	{ "Int Mic Switch", 0 }, { "DMIC Enable Switch", 0 },
	{ "Headset Mic Switch", 1 },
};

static const struct jack_outputs ACP5X_JACK = {
	"Headset Mic Jack", ACP5X_MIC_OUTPUTS, sizeof ACP5X_MIC_OUTPUTS / sizeof *ACP5X_MIC_OUTPUTS,
};

static void set_item(struct mixer_ctl *ctl, const char *name, const char *item)
{
	if (mixer_ctl_set_enum_by_string(ctl, item))
		return;
	printf("%s = %s\n", name, item);
	touched++;
}

static void set_setting(struct mixer *mixer, const struct ctl_setting *setting)
{
	struct mixer_ctl *ctl = mixer_get_ctl_by_name(mixer, setting->name);
	if (!ctl)
		return;
	if (setting->item) {
		set_item(ctl, setting->name, setting->item);
		return;
	}
	set_value(ctl, setting->name, setting->value);
}

static void set_acp5x(struct mixer *mixer)
{
	if (!is_card(mixer, "acp5x"))
		return;
	for (size_t i = 0; i < sizeof ACP5X_SEQUENCE / sizeof *ACP5X_SEQUENCE; i++) {
		const char *name = ACP5X_SEQUENCE[i].name;
		set_setting(mixer, &ACP5X_SEQUENCE[i]);
		if (!strcmp(name, "ADC Phase Switch"))
			set_bytes(mixer, "BIQ Coefficients", ACP5X_BIQ, sizeof ACP5X_BIQ);
	}
	set_jack_outputs(mixer, &ACP5X_JACK);
}

/*
 * The preload of each CS35L41 loads its DSP's firmware (wm_adsp2_preloader_put waits for it), and a loaded firmware
 * makes the DSP's coefficient controls ("Left DSP1 Protection ...", made a moment later by wm_adsp_ctl_work). With
 * no firmware (a file missing, a load that failed) the DSP never plays, and "PCM Source" on DSP is silence: both
 * amplifiers go back to ASP, which plays the left channel on both speakers, mono but not silent. tinyalsa reads the
 * controls only when the mixer is opened, so the card is opened again on each look.
 */
static const char *const ACP5X_AMPS[] = { "Left", "Right" };

static int is_dsp_coefficient(const char *name, const char *amp)
{
	char prefix[16], preload[32], firmware[32];
	snprintf(prefix, sizeof prefix, "%s DSP1", amp);
	snprintf(preload, sizeof preload, "%s Preload Switch", prefix);
	snprintf(firmware, sizeof firmware, "%s Firmware", prefix);
	return !strncmp(name, prefix, strlen(prefix)) && strcmp(name, preload) && strcmp(name, firmware);
}

static int has_dsp_coefficients(struct mixer *mixer, const char *amp)
{
	for (unsigned i = 0; i < mixer_get_num_ctls(mixer); i++) {
		const char *name = mixer_ctl_get_name(mixer_get_ctl(mixer, i));
		if (name && is_dsp_coefficient(name, amp))
			return 1;
	}
	return 0;
}

/* Whether both DSPs have their coefficient controls, looked for on a mixer opened now. */
static int are_dsps_loaded(unsigned card)
{
	struct mixer *mixer = mixer_open(card);
	int loaded;
	if (!mixer)
		return 0;
	loaded = has_dsp_coefficients(mixer, ACP5X_AMPS[0]) && has_dsp_coefficients(mixer, ACP5X_AMPS[1]);
	mixer_close(mixer);
	return loaded;
}

/* Waits up to 5 s for the DSPs' firmware; without it the amplifiers play from ASP. */
static void check_acp5x_dsps(struct mixer *mixer, unsigned card)
{
	if (!is_card(mixer, "acp5x") || !has_ctl(mixer, "Left DSP1 Preload Switch"))
		return;
	for (int i = 0; i < 50; i++) {
		if (are_dsps_loaded(card)) {
			printf("speaker DSP firmware loaded\n");
			return;
		}
		usleep(100 * 1000);
	}
	printf("speaker DSP did not start, PCM Source back to ASP (mono)\n");
	for (size_t i = 0; i < sizeof ACP5X_AMPS / sizeof *ACP5X_AMPS; i++) {
		char name[32];
		struct mixer_ctl *ctl;
		snprintf(name, sizeof name, "%s PCM Source", ACP5X_AMPS[i]);
		ctl = mixer_get_ctl_by_name(mixer, name);
		if (ctl)
			set_item(ctl, name, "ASP");
	}
}

/*
 * A Bay Trail or Cherry Trail board (the Atom's SST DSP with an ES8316, #328: a Chuwi Hi12) has a mixer inside
 * the DSP: the front-end PCMs reach the codec's SSP only when the media and codec_out switches are on, and
 * the kernel leaves them off, so the HAL opens PCM 0 and the kernel answers "no backend DAIs enabled". The
 * list is the bytcr UCM platform sequence (alsa-ucm-conf 2dded92, ucm2/platforms/bytcr/PlatformEnableSeq.conf),
 * with each control matched by its name. Like the profile, it runs only when the DSP's mixer exists.
 */
static const struct { const char *name; int value; } SST_ROUTES[] = {
	{ "media0_in Gain 0 Switch", 1 },
	{ "media0_in Gain 0 Volume", 0 },
	{ "media1_in Gain 0 Switch", 1 },
	{ "media1_in Gain 0 Volume", 0 },
	{ "media2_in Gain 0 Switch", 0 },
	{ "media3_in Gain 0 Switch", 1 },
	{ "media3_in Gain 0 Volume", 0 },
	{ "media0_out mix 0 media0_in Switch", 1 },
	{ "media0_out mix 0 media1_in Switch", 1 },
	{ "media0_out mix 0 media2_in Switch", 0 },
	{ "media0_out mix 0 media3_in Switch", 1 },
	{ "media1_out mix 0 media0_in Switch", 0 },
	{ "media1_out mix 0 media1_in Switch", 0 },
	{ "media1_out mix 0 media2_in Switch", 0 },
	{ "media1_out mix 0 media3_in Switch", 0 },
	{ "pcm0_in Gain 0 Switch", 1 },
	{ "pcm0_in Gain 0 Volume", 0 },
	{ "pcm1_in Gain 0 Switch", 0 },
	{ "codec_out0 mix 0 codec_in0 Switch", 0 },
	{ "codec_out0 mix 0 codec_in1 Switch", 0 },
	{ "codec_out0 mix 0 media_loop1_in Switch", 0 },
	{ "codec_out0 mix 0 media_loop2_in Switch", 0 },
	{ "codec_out0 mix 0 pcm0_in Switch", 1 },
	{ "codec_out0 mix 0 pcm1_in Switch", 0 },
	{ "codec_out0 mix 0 sprot_loop_in Switch", 0 },
	{ "codec_out0 Gain 0 Switch", 1 },
	{ "codec_out0 Gain 0 Volume", 0 },
	{ "modem_out mix 0 codec_in0 Switch", 0 },
	{ "modem_out mix 0 codec_in1 Switch", 0 },
	{ "modem_out mix 0 media_loop1_in Switch", 0 },
	{ "modem_out mix 0 media_loop2_in Switch", 0 },
	{ "modem_out mix 0 pcm0_in Switch", 1 },
	{ "modem_out mix 0 pcm1_in Switch", 0 },
	{ "modem_out mix 0 sprot_loop_in Switch", 0 },
	{ "modem_out Gain 0 Switch", 1 },
	{ "modem_out Gain 0 Volume", 0 },
	{ "codec_in0 Gain 0 Switch", 1 },
	{ "codec_in0 Gain 0 Volume", 0 },
	{ "modem_in Gain 0 Switch", 1 },
	{ "modem_in Gain 0 Volume", 0 },
	{ "pcm1_out mix 0 codec_in0 Switch", 1 },
	{ "pcm1_out mix 0 modem_in Switch", 1 },
	{ "pcm1_out mix 0 codec_in1 Switch", 0 },
	{ "pcm1_out mix 0 media_loop1_in Switch", 0 },
	{ "pcm1_out mix 0 media_loop2_in Switch", 0 },
	{ "pcm1_out mix 0 pcm0_in Switch", 0 },
	{ "pcm1_out mix 0 pcm1_in Switch", 0 },
	{ "pcm1_out mix 0 sprot_loop_in Switch", 0 },
	{ "pcm1_out Gain 0 Switch", 1 },
	{ "pcm1_out Gain 0 Volume", 0 },
	{ "codec_out1 mix 0 codec_in0 Switch", 0 },
	{ "codec_out1 mix 0 codec_in1 Switch", 0 },
	{ "codec_out1 mix 0 media_loop1_in Switch", 0 },
	{ "codec_out1 mix 0 media_loop2_in Switch", 0 },
	{ "codec_out1 mix 0 pcm0_in Switch", 0 },
	{ "codec_out1 mix 0 pcm1_in Switch", 0 },
	{ "codec_out1 mix 0 sprot_loop_in Switch", 0 },
	{ "codec_out1 Gain 0 Switch", 0 },
	{ "codec_in1 Gain 0 Switch", 0 },
	{ "media_loop1_out mix 0 codec_in0 Switch", 0 },
	{ "media_loop1_out mix 0 codec_in1 Switch", 0 },
	{ "media_loop1_out mix 0 media_loop1_in Switch", 0 },
	{ "media_loop1_out mix 0 media_loop2_in Switch", 0 },
	{ "media_loop1_out mix 0 pcm0_in Switch", 0 },
	{ "media_loop1_out mix 0 pcm1_in Switch", 0 },
	{ "media_loop1_out mix 0 sprot_loop_in Switch", 0 },
	{ "media_loop2_out mix 0 codec_in0 Switch", 0 },
	{ "media_loop2_out mix 0 codec_in1 Switch", 0 },
	{ "media_loop2_out mix 0 media_loop1_in Switch", 0 },
	{ "media_loop2_out mix 0 media_loop2_in Switch", 0 },
	{ "media_loop2_out mix 0 pcm0_in Switch", 0 },
	{ "media_loop2_out mix 0 pcm1_in Switch", 0 },
	{ "media_loop2_out mix 0 sprot_loop_in Switch", 0 },
	{ "sprot_loop_out mix 0 codec_in0 Switch", 0 },
	{ "sprot_loop_out mix 0 codec_in1 Switch", 0 },
	{ "sprot_loop_out mix 0 media_loop1_in Switch", 0 },
	{ "sprot_loop_out mix 0 media_loop2_in Switch", 0 },
	{ "sprot_loop_out mix 0 pcm0_in Switch", 0 },
	{ "sprot_loop_out mix 0 pcm1_in Switch", 0 },
	{ "sprot_loop_out mix 0 sprot_loop_in Switch", 0 },
};

static const struct { const char *name; int value; } ES8316_LEVELS[] = {
	{ "Headphone Playback Volume", 3 }, { "Headphone Mixer Volume", 11 }, { "DAC Playback Volume", 192 },
	{ "ALC Capture Switch", 0 }, { "ADC Capture Volume", 192 }, { "ADC PGA Gain Volume", 7 },
	{ "Internal Mic Switch", 1 }, { "Left Headphone Mixer Left DAC Switch", 1 },
	{ "Right Headphone Mixer Right DAC Switch", 1 },
};

/*
 * The NAU88L24 of the Cherry Trail boards (chtnau8824, #294: a Mobile Demand Flex10A) starts with its
 * speaker mixer muted and the Ext Spk switch off. alsa-ucm-conf, ucm2/codecs/nau8824 and
 * Intel/chtnau8824/HiFi.conf.
 */
static const struct { const char *name; int value; } NAU8824_LEVELS[] = {
	{ "DACL Channel Source", 0 }, { "DACR Channel Source", 1 },
	{ "Speaker Left DACL Volume", 1 }, { "Speaker Left DACR Volume", 0 },
	{ "Speaker Right DACL Volume", 0 }, { "Speaker Right DACR Volume", 1 },
	{ "Ext Spk Switch", 1 }, { "Headphone Switch", 1 },
	{ "DMIC1 Enable Switch", 0 }, { "DMIC2 Enable Switch", 0 },
	{ "DMIC3 Enable Switch", 0 }, { "DMIC4 Enable Switch", 0 },
	{ "MIC1 Volume", 14 }, { "MIC2 Volume", 14 },
	{ "ADC CH0 Select", 0 }, { "ADC CH1 Select", 0 },
	{ "Int Mic Switch", 1 }, { "Left ADC MIC Switch", 1 }, { "Right ADC MIC Switch", 1 },
};

/*
 * The RT5640 of the Bay Trail boards (bytcr-rt5640, #350: an ASUS T100TA) starts with every DAC, speaker
 * and headphone mixer switch off, so the DSP routes alone stay silent. DAC to the speaker and headphone
 * mixers, IN1 internal mic to ADC1. alsa-ucm-conf codecs/rt5640 EnableSeq, Speaker, HeadPhones and
 * IN1-InternalMic. Its loop runs after the ES8316 one, whose ADC Capture Volume of 192 is out of range here.
 */
static const struct { const char *name; int value; } RT5640_LEVELS[] = {
	{ "DAC MIXL INF1 Switch", 1 }, { "DAC MIXR INF1 Switch", 1 },
	{ "Stereo DAC MIXL DAC L1 Switch", 1 }, { "Stereo DAC MIXR DAC R1 Switch", 1 },
	{ "Stereo DAC MIXL DAC L2 Switch", 1 }, { "Stereo DAC MIXR DAC R2 Switch", 1 },
	{ "OUT MIXL DAC L1 Switch", 1 }, { "OUT MIXR DAC R1 Switch", 1 },
	{ "SPK MIXL DAC L1 Switch", 1 }, { "SPK MIXR DAC R1 Switch", 1 },
	{ "SPOL MIX SPKVOL L Switch", 1 }, { "SPOR MIX SPKVOL R Switch", 1 },
	{ "Speaker Channel Switch", 1 }, { "Speaker L Playback Switch", 1 }, { "Speaker R Playback Switch", 1 },
	{ "Speaker Playback Volume", 35 },
	{ "HPO MIX HPVOL Switch", 1 }, { "HP Channel Switch", 1 },
	{ "HP L Playback Switch", 1 }, { "HP R Playback Switch", 1 }, { "HP Playback Volume", 29 },
	{ "DAC2 Playback Switch", 1 },
	{ "Stereo ADC1 Mux", 1 /* ADC */ }, { "ADC Capture Switch", 1 }, { "ADC Capture Volume", 71 },
	{ "ADC Boost Gain", 0 }, { "IN1 Boost", 8 }, { "IN2 Boost", 1 }, { "IN3 Boost", 8 },
	{ "RECMIXL BST1 Switch", 1 }, { "RECMIXR BST1 Switch", 1 },
	{ "Stereo ADC MIXL ADC1 Switch", 1 }, { "Stereo ADC MIXR ADC1 Switch", 1 },
};

/*
 * The RT5645 and RT5650 of the Cherry Trail boards (cht-bsw-rt5645, chtrt5650, #395: a Dell Chromebook 11 3189)
 * start with the DAC routes, the output mixers and the speaker and headphone switches off. alsa-ucm-conf
 * codecs/rt5645 EnableSeq, SpeakerEnableSeq and HeadphonesEnableSeq, Intel/chtrt5650/HiFi.conf (Mic1: the
 * internal DMIC through the ADC2 path). The speaker and the headphones are set after the table, from the
 * headphone jack (RT5645_JACK), and the microphone from the headset microphone jack (RT5645_MIC_JACK).
 * "DAC L2 Mux" and "DAC R2 Mux" take item 1, IF2 DAC, as the profile does: item 0 is IF1 DAC (rt5645_dac12_src).
 */
static const struct { const char *name; int value; } RT5645_LEVELS[] = {
	{ "DAC1 L Mux", 0 /* IF1 DAC */ }, { "DAC1 R Mux", 0 /* IF1 DAC */ },
	{ "DAC1 MIXL DAC1 Switch", 1 }, { "DAC1 MIXR DAC1 Switch", 1 },
	{ "Stereo DAC MIXL DAC L1 Switch", 1 }, { "Stereo DAC MIXR DAC R1 Switch", 1 },
	{ "DAC L2 Mux", 1 /* IF2 DAC */ }, { "DAC R2 Mux", 1 /* IF2 DAC */ },
	{ "Mono DAC MIXL DAC L2 Switch", 1 }, { "Mono DAC MIXR DAC R2 Switch", 1 },
	{ "DAC2 Playback Switch", 1 },
	{ "HPOVOL MIXL DAC1 Switch", 1 }, { "HPOVOL MIXR DAC1 Switch", 1 },
	{ "HPOVOL MIXL DAC2 Switch", 1 }, { "HPOVOL MIXR DAC2 Switch", 1 },
	{ "HPO MIX HPVOL Switch", 1 }, { "HPOVOL L Switch", 1 }, { "HPOVOL R Switch", 1 },
	{ "SPK MIXL DAC L1 Switch", 1 }, { "SPK MIXR DAC R1 Switch", 1 },
	{ "SPK MIXL DAC L2 Switch", 1 }, { "SPK MIXR DAC R2 Switch", 1 },
	{ "SPOL MIX SPKVOL L Switch", 1 }, { "SPOR MIX SPKVOL R Switch", 1 },
	{ "SPKVOL L Switch", 1 }, { "SPKVOL R Switch", 1 },
	{ "DAC1 Playback Volume", 77 }, { "Speaker ClassD Playback Volume", 4 },
	{ "I2S2 Func Switch", 0 }, { "RT5650 IF1 ADC Mux", 0 },
	{ "Speaker Playback Volume", 31 }, { "Headphone Playback Volume", 25 },
	{ "Stereo1 DMIC Mux", 0 }, { "Stereo1 ADC2 Mux", 1 /* DMIC */ }, { "ADC Capture Switch", 1 },
	{ "ADC Capture Volume", 55 }, { "ADC Boost Capture Volume", 0 },
	{ "Mono ADC Capture Volume", 55 }, { "Mono ADC Boost Capture Volume", 0 }, { "IN Capture Volume", 27 },
	{ "Int Mic Switch", 1 },
	{ "Sto1 ADC MIXL ADC2 Switch", 1 }, { "Sto1 ADC MIXR ADC2 Switch", 1 },
};

/*
 * The RT5659 of a Xiaomi Mi Pad 2 (cht-bsw-rt5659, #579) plays its speakers through two TFA9890 amplifiers on the codec's
 * AIF2: the codec sends its DAC's mix out of AIF2 ("IF2 ADC Mux" = DAC_REF) and each amplifier takes one channel ("Left
 * Amp Input" and "Right Amp Input", the machine driver's prefixes). The codec starts with its headphone outputs muted
 * (HP_VOL's mute bits), and its record path off. The rest is the board's UCM profile (xiaomi-latte-dev/docs,
 * fix_file/audio/codecs/rt5659 EnableSeq and IntMic): the internal microphones on IN3 and IN4 through BST3 and BST4 to
 * ADC1, and the DSP's codec_out0 at -14.4 dB (72 % in the profile), since the amplifiers run with their DSP bypassed. The
 * headset microphone follows its jack (RT5659_MIC_JACK); the speakers go off with headphones in by the machine driver.
 */
static const struct ctl_setting RT5659_SEQUENCE[] = {
	{ "codec_out0 Gain 0 Volume", -144, NULL },
	{ "IF2 ADC Mux", 0, "DAC_REF" }, { "IF3 ADC Mux", 0, "IF_ADC1" },
	{ "DAC1 Playback Switch", 1, NULL },
	{ "Left Amp Input", 0, "Left" }, { "Right Amp Input", 0, "Right" },
	{ "HPO L Playback Switch", 1, NULL }, { "HPO R Playback Switch", 1, NULL },
	{ "STO1 ADC Capture Switch", 1, NULL },
	{ "IN3 Boost Volume", 45, NULL }, { "IN4 Boost Volume", 45, NULL }, { "IN1 Boost Volume", 64, NULL },
	{ "Stereo1 ADC Source", 0, "ADC1" }, { "Stereo1 ADC1 Source", 0, "ADC" },
	{ "Stereo1 ADC MIXL ADC1 Switch", 1, NULL }, { "Stereo1 ADC MIXR ADC1 Switch", 1, NULL },
	{ "DAC1 MIXL Stereo ADC Switch", 0, NULL }, { "DAC1 MIXR Stereo ADC Switch", 0, NULL },
	{ "IN Capture Volume", 23, NULL }, { "STO1 ADC Capture Volume", 70, NULL },
};

/*
 * The internal microphones and the headset's record one at a time, as the profile's IntMic and HeadsetMic devices do
 * (ConflictingDevice, JackControl "Headset Mic Jack"): the headset microphone is IN1 through BST1.
 */
static const struct jack_output RT5659_MIC_OUTPUTS[] = {
	{ "Int Mic Switch", 0 }, { "RECMIX1L BST3 Switch", 0 }, { "RECMIX1R BST4 Switch", 0 },
	{ "Headset Mic Switch", 1 }, { "RECMIX1L BST1 Switch", 1 }, { "RECMIX1R BST1 Switch", 1 },
};

static const struct jack_outputs RT5659_MIC_JACK = {
	"Headset Mic Jack", RT5659_MIC_OUTPUTS, sizeof RT5659_MIC_OUTPUTS / sizeof *RT5659_MIC_OUTPUTS,
};

static int has_sst(struct mixer *mixer)
{
	for (unsigned i = 0; i < mixer_get_num_ctls(mixer); i++) {
		const char *name = mixer_ctl_get_name(mixer_get_ctl(mixer, i));
		if (name && ends_with(name, "media0_in Gain 0 Switch"))
			return 1;
	}
	return 0;
}

/*
 * The speaker and the headphones of an RT5645 or RT5650 play one at a time, as the UCM profile's Speaker and
 * Headphones devices do (Intel/chtrt5650/HiFi.conf, ConflictingDevice, JackControl "Headphone Jack"; codecs/rt5645
 * SpeakerEnableSeq and HeadphonesEnableSeq). The machine driver's jack turns only the headphone pin on and off,
 * and the speaker went on playing with headphones in (#431). The switches of the output that goes off are
 * written first, as in the profile. With no "Headphone Jack" control both outputs stay on.
 */
static const struct jack_output RT5645_OUTPUTS[] = {
	{ "Ext Spk Switch", 0 }, { "Speaker Channel Switch", 0 },
	{ "Headphone Switch", 1 }, { "Headphone Channel Switch", 1 },
};

static const struct jack_outputs RT5645_JACK = {
	"Headphone Jack", RT5645_OUTPUTS, sizeof RT5645_OUTPUTS / sizeof *RT5645_OUTPUTS,
};

/*
 * The internal microphone and the headset's record one at a time, as the chtrt5650 UCM profile's Mic1 and Mic2
 * devices do (Mic2: JackControl "Headset Mic Jack", JackHWMute "Mic1"; codecs/rt5645 HSMicEnableSeq and
 * HSMicDisableSeq, "IN1 Boost" 1 and 0). The internal DMIC goes to the ADC through ADC2, the headset microphone
 * (IN1, through BST1 and the record mixer) through ADC1. Only the DMIC path was set, so with a headset in
 * Android recorded from "the headset" and got the DMIC path (#548: a Dell Chromebook 11 3189). The machine
 * driver's "Headset Mic Jack" is in only while a headset with a microphone is in; plain headphones leave the
 * internal microphone on.
 */
static const struct jack_output RT5645_MIC_OUTPUTS[] = {
	{ "Sto1 ADC MIXL ADC2 Switch", 0 }, { "Sto1 ADC MIXR ADC2 Switch", 0 }, { "Int Mic Switch", 0 },
	{ "Headset Mic Switch", 1 }, { "Sto1 ADC MIXL ADC1 Switch", 1 }, { "Sto1 ADC MIXR ADC1 Switch", 1 },
	{ "RECMIXL BST1 Switch", 1 }, { "RECMIXR BST1 Switch", 1 }, { "IN1 Boost", 1 },
};

static const struct jack_outputs RT5645_MIC_JACK = {
	"Headset Mic Jack", RT5645_MIC_OUTPUTS, sizeof RT5645_MIC_OUTPUTS / sizeof *RT5645_MIC_OUTPUTS,
};

static int is_rt5659(struct mixer *mixer)
{
	return has_sst(mixer) && is_card(mixer, "cht-bsw-rt5659");
}

static int is_rt5645(struct mixer *mixer)
{
	return has_sst(mixer) && has_ctl(mixer, "DAC1 MIXL DAC1 Switch") && !is_rt5659(mixer);
}

/*
 * The MAX98090 of a Cherry Trail Chromebook (chtmax98090, #749) comes out of its reset with "DMIC Mux" on ADC: the
 * record path reads the analog inputs, whose mixers are off, and the built-in microphone (a DMIC, "Int Mic" routed to
 * DMICL by cht_bsw_max98090_ti) stayed off in DAPM, so the HAL read nothing from the capture PCM. The NAU88L24 table
 * above also matches its "MIC2 Volume", which this sequence sets again. alsa-ucm-conf Intel/chtmax98090/HiFi.conf with
 * codecs/max98090 EnableSeq, without the speaker and headphone levels (playback already worked with the reset ones).
 */
static const struct ctl_setting MAX98090_SEQUENCE[] = {
	{ "Left Speaker Mixer Left DAC Switch", 1, NULL }, { "Right Speaker Mixer Right DAC Switch", 1, NULL },
	{ "Digital EQ 3 Band Switch", 0, NULL }, { "Digital EQ 5 Band Switch", 0, NULL },
	{ "Digital EQ 7 Band Switch", 0, NULL }, { "Biquad Switch", 0, NULL },
	{ "Filter Mode", 0, "Music" }, { "ADC Oversampling Rate", 0, NULL },
	{ "MIC2 Mux", 0, "IN34" }, { "MIC2 Volume", 10, NULL }, { "MIC2 Boost Volume", 0, NULL },
	{ "ADCR Boost Volume", 4, NULL }, { "ADCL Boost Volume", 4, NULL },
	{ "ADCR Volume", 11, NULL }, { "ADCL Volume", 11, NULL },
	{ "Playback Path DC Blocking", 1, NULL },
};

/*
 * The internal microphone and the headset's record one at a time, as the profile's Mic and Headset devices do
 * (codecs/max98090 InternalMic.conf and HeadsetMic.conf, ConflictingDevice, JackControl "Headset Mic Jack"). The DMIC
 * Mux picks the DMIC (1) or the ADC (0), and the headset microphone is IN34 through MIC2 into both ADC mixers.
 */
static const struct jack_output MAX98090_MIC_OUTPUTS[] = {
	{ "Int Mic Switch", 0 }, { "DMIC Mux", 0 },
	{ "Headset Mic Switch", 1 }, { "Record Path DC Blocking", 1 },
	{ "Left ADC Mixer MIC2 Switch", 1 }, { "Right ADC Mixer MIC2 Switch", 1 },
};

static const struct jack_outputs MAX98090_MIC_JACK = {
	"Headset Mic Jack", MAX98090_MIC_OUTPUTS, sizeof MAX98090_MIC_OUTPUTS / sizeof *MAX98090_MIC_OUTPUTS,
};

static int is_max98090(struct mixer *mixer)
{
	return has_sst(mixer) && has_ctl(mixer, "DMIC Mux") && has_ctl(mixer, "MIC2 Mux");
}

/*
 * The RT5650's speaker equalizer ("Speaker HWEQ"): register and value pairs, 16 bits each, big-endian, ending with
 * EQ_CTRL2 (0x00b1). The codec keeps them and writes them to its registers each time the speaker powers up
 * (rt5645_spk_event). The rest of the control stays zero.
 *
 * Each Chromebook gets the equalizer of its own ChromeOS profile (board-overlays, overlay-<board> chtrt5650
 * HiFi.conf): Banon and Edgar the one alsa-ucm-conf's Intel/chtrt5650/HiFi.conf sets on every chtrt5650 card,
 * Celes its own, and the other boards (Kefka, Wizpig, Setzer, Relm, Terra, Ultima, Reks) none, since ChromeOS
 * equalizes their speakers in software (CRAS dsp.ini). A Dell Chromebook 11 3180 (Kefka) played only its left
 * speaker with the Banon and Edgar equalizer (#767). The board is the product field of the card's long name, the
 * machine driver's DMI name ("GOOGLE-Kefka-1.0").
 */
static const unsigned char RT5650_EDGAR_HWEQ[] = {
	1, 164, 237, 135, 1, 165, 0, 0, 1, 166, 237, 135, 1, 167, 0, 0,
	1, 192, 30, 196, 1, 193, 0, 0, 1, 194, 30, 196, 1, 195, 0, 0,
	1, 196, 31, 180, 1, 197, 0, 75, 1, 198, 31, 180, 1, 199, 31, 180,
	1, 200, 0, 75, 1, 201, 31, 180, 0, 177, 51, 224,
};

static const unsigned char RT5650_CELES_HWEQ[] = {
	1, 192, 4, 184, 1, 193, 253, 2, 1, 194, 4, 184, 1, 195, 253, 2,
	0, 177, 0, 32,
};

static const struct { const char *board; const unsigned char *hweq; size_t size; } RT5650_BOARD_HWEQ[] = {
	{ "Banon", RT5650_EDGAR_HWEQ, sizeof RT5650_EDGAR_HWEQ },
	{ "Edgar", RT5650_EDGAR_HWEQ, sizeof RT5650_EDGAR_HWEQ },
	{ "Celes", RT5650_CELES_HWEQ, sizeof RT5650_CELES_HWEQ },
};

/* The card's long name, as the kernel gives it (SNDRV_CTL_IOCTL_CARD_INFO). */
static int read_card_longname(unsigned card, char *longname, size_t size)
{
	char path[32];
	struct snd_ctl_card_info info;
	int fd, ok;
	snprintf(path, sizeof path, "/dev/snd/controlC%u", card);
	fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return 0;
	memset(&info, 0, sizeof info);
	ok = ioctl(fd, SNDRV_CTL_IOCTL_CARD_INFO, &info) == 0;
	close(fd);
	if (ok)
		snprintf(longname, size, "%.*s", (int)sizeof info.longname, (const char *)info.longname);
	return ok;
}

/* Whether the product field of a DMI long name ("vendor-product-version") is BOARD. */
static int is_dmi_product(const char *longname, const char *board)
{
	const char *product = strchr(longname, '-');
	size_t length = strlen(board);
	return product && !strncasecmp(product + 1, board, length) &&
	       (product[1 + length] == '-' || product[1 + length] == '\0');
}

static void set_rt5650_hweq(struct mixer *mixer, unsigned card)
{
	char longname[96];
	if (!read_card_longname(card, longname, sizeof longname))
		return;
	for (size_t i = 0; i < sizeof RT5650_BOARD_HWEQ / sizeof *RT5650_BOARD_HWEQ; i++)
		if (is_dmi_product(longname, RT5650_BOARD_HWEQ[i].board)) {
			set_bytes(mixer, "Speaker HWEQ", RT5650_BOARD_HWEQ[i].hweq, RT5650_BOARD_HWEQ[i].size);
			return;
		}
	printf("Speaker HWEQ: none for %s\n", longname);
}

/*
 * The internal microphone of an RT5650 card is on the codec's second DMIC: the machine driver routes "Int Mic" to
 * DMIC L2 and R2 (cht_rt5650_audio_map), and the kernel gives DMIC2 its data pin (IN2P, intel_braswell_platform_data).
 * The table's "Stereo1 DMIC Mux" = DMIC1 is the RT5645 boards' (DMIC L1 and R1), and with it the microphone path of a
 * Dell Chromebook 11 3180 or 3189 stayed open. ChromeOS sets 1 in the UCM profile of these Chromebooks (Kefka, Wizpig,
 * Celes: "Stereo1 DMIC Mux" 1).
 */
static void set_rt5650(struct mixer *mixer, unsigned card)
{
	struct mixer_ctl *dmic = mixer_get_ctl_by_name(mixer, "Stereo1 DMIC Mux");
	set_rt5650_hweq(mixer, card);
	if (dmic)
		set_value(dmic, "Stereo1 DMIC Mux", 1 /* DMIC2 */);
}

/*
 * The ES8316/ES8336 levels on every card with that codec, SST (bytcht_es8316) and SOF (sof-essx8336, #458)
 * alike: after its hardware reset the codec keeps its own defaults, and pc-mixer set these levels only on SST
 * cards, so a Jasper Lake ES8336 played with whatever the reset left.
 */
static void set_es8316(struct mixer *mixer)
{
	if (!has_ctl(mixer, "Left Headphone Mixer Left DAC Switch"))
		return;
	for (unsigned i = 0; i < mixer_get_num_ctls(mixer); i++) {
		struct mixer_ctl *ctl = mixer_get_ctl(mixer, i);
		const char *name = mixer_ctl_get_name(ctl);
		if (!name)
			continue;
		for (size_t j = 0; j < sizeof ES8316_LEVELS / sizeof *ES8316_LEVELS; j++)
			if (!strcmp(name, ES8316_LEVELS[j].name))
				set_value(ctl, name, ES8316_LEVELS[j].value);
	}
}

/*
 * A Chromebook's DA7219 headset codec (SOF sof-glkda7219max, sof-cmlda7219max, #555: a Lenovo 500e Gen 2) keeps its
 * reset values: the DAC muted and off the output mixers, the microphone, input mixer and ADC muted, and the right
 * channel of the recording taken from the tone generator. The headphones and the headset microphone stayed silent.
 * The list is the HiFi verb of the DA7219 UCM profile (chromebook-ucm-conf, avs/avs_da7219/HiFi.conf) without its
 * jack pins, which the machine driver's jack turns on and off. "Mic Switch" goes on with it (the profile's headset
 * microphone device): the internal microphones are a PCM of their own.
 */
static const struct ctl_setting DA7219_SEQUENCE[] = {
	{ "Playback Digital Volume", 111, NULL }, { "Playback Digital Switch", 1, NULL },
	{ "Out DACL Mux", 0, "DAIL" }, { "Out DACR Mux", 0, "DAIR" },
	{ "Mixer Out FilterL DACL Switch", 1, NULL }, { "Mixer Out FilterR DACR Switch", 1, NULL },
	{ "ST Mixer Out FilterL Out FilterL Switch", 1, NULL }, { "ST Mixer Out FilterR Out FilterR Switch", 1, NULL },
	{ "Mic Volume", 5, NULL }, { "Capture Digital Volume", 111, NULL }, { "Capture Digital Switch", 1, NULL },
	{ "Mixin Volume", 10, NULL }, { "Mixin Switch", 1, NULL }, { "Mixer In Mic Switch", 1, NULL },
	{ "Out DAIL Mux", 0, "ADC" }, { "Out DAIR Mux", 0, "ADC" },
	{ "Gain Ramp Rate", 0, "Nominal Rate" }, { "Mic Switch", 1, NULL },
};

static void set_da7219(struct mixer *mixer)
{
	if (!has_ctl(mixer, "Mixer Out FilterL DACL Switch"))
		return;
	for (size_t i = 0; i < sizeof DA7219_SEQUENCE / sizeof *DA7219_SEQUENCE; i++)
		set_setting(mixer, &DA7219_SEQUENCE[i]);
}

/*
 * A Chromebook's CS42L42 headset codec (SOF sof-cs42l42: a Dell Chromebook 3110, Google Cret, #568) comes out of its
 * reset with its headphone mixer at the mute step ("Mixer Volume" 0, register 0x3f), and the headphones stayed silent
 * while the jack was detected and the HAL played on the headset PCM. On Linux the sound server moves that level (the
 * profile's PlaybackMixerElem "Mixer"): it goes to its top, 0 dB. The rest is the CS42L42 UCM profile's
 * (chromebook-ucm-conf, codecs/cs42l42/init.conf and the Headphones device of sof-cs42l42/HiFi.conf): the DAC's
 * high-pass filter, and the headset microphone's ADC at +12 dB with its digital boost. The jack pins stay with the
 * machine driver's jack.
 */
static const struct ctl_setting CS42L42_SEQUENCE[] = {
	{ "DAC HPF Switch", 1, NULL }, { "ADC Volume", 109, NULL }, { "ADC Boost Switch", 1, NULL },
};

static void set_cs42l42(struct mixer *mixer)
{
	if (!has_ctl(mixer, "ADC Weak Force Switch"))
		return;
	set_all(mixer, "Mixer Volume", 1);
	for (size_t i = 0; i < sizeof CS42L42_SEQUENCE / sizeof *CS42L42_SEQUENCE; i++)
		set_setting(mixer, &CS42L42_SEQUENCE[i]);
}

/*
 * A Chromebook's SSM4567 speaker amplifiers (Intel AVS, avs_ssm4567: a card of their own, the amplifiers named Left
 * and Right, #578) get the verb and the Speaker device of their UCM profile (chromebook-ucm-conf, avs/avs_ssm4567):
 * each amplifier's boost, DAC high-pass filter and low-power mode, the speaker pins, and the amplifier level at
 * +10.875 dB (219) with the topology's "DSP Volume" at about -8 dB (858993480). The two levels go together: the kernel
 * starts the DSP volume at its top (kernel/patches 0013), where the amplifier level alone would clip, so a topology
 * without that control leaves the amplifiers at their reset level, 0 dB.
 */
static const struct ctl_setting SSM4567_SEQUENCE[] = {
	{ "Left Amplifier Boost Switch", 1, NULL }, { "Right Amplifier Boost Switch", 1, NULL },
	{ "Left DAC High Pass Filter Switch", 1, NULL }, { "Right DAC High Pass Filter Switch", 1, NULL },
	{ "Left DAC Low Power Mode Switch", 1, NULL }, { "Right DAC Low Power Mode Switch", 1, NULL },
	{ "Left Speaker Switch", 1, NULL }, { "Right Speaker Switch", 1, NULL },
};

static const struct ctl_setting SSM4567_LEVELS[] = {
	{ "DSP Volume", 858993480, NULL },
	{ "Left Master Playback Volume", 219, NULL }, { "Right Master Playback Volume", 219, NULL },
};

static void set_ssm4567(struct mixer *mixer)
{
	if (!has_ctl(mixer, "Left Amplifier Boost Switch"))
		return;
	for (size_t i = 0; i < sizeof SSM4567_SEQUENCE / sizeof *SSM4567_SEQUENCE; i++)
		set_setting(mixer, &SSM4567_SEQUENCE[i]);
	if (!has_ctl(mixer, "DSP Volume"))
		return;
	for (size_t i = 0; i < sizeof SSM4567_LEVELS / sizeof *SSM4567_LEVELS; i++)
		set_setting(mixer, &SSM4567_LEVELS[i]);
}

static void set_sst(struct mixer *mixer, unsigned card)
{
	if (!has_sst(mixer))
		return;
	int rt5645 = is_rt5645(mixer);
	int rt5659 = is_rt5659(mixer);
	for (unsigned i = 0; i < mixer_get_num_ctls(mixer); i++) {
		struct mixer_ctl *ctl = mixer_get_ctl(mixer, i);
		const char *name = mixer_ctl_get_name(ctl);
		if (!name)
			continue;
		for (size_t j = 0; j < sizeof SST_ROUTES / sizeof *SST_ROUTES; j++)
			if (ends_with(name, SST_ROUTES[j].name))
				set_value(ctl, name, SST_ROUTES[j].value);
		for (size_t j = 0; j < sizeof NAU8824_LEVELS / sizeof *NAU8824_LEVELS; j++)
			if (!strcmp(name, NAU8824_LEVELS[j].name))
				set_value(ctl, name, NAU8824_LEVELS[j].value);
		for (size_t j = 0; !rt5645 && !rt5659 && j < sizeof RT5640_LEVELS / sizeof *RT5640_LEVELS; j++)
			if (!strcmp(name, RT5640_LEVELS[j].name))
				set_value(ctl, name, RT5640_LEVELS[j].value);
		for (size_t j = 0; rt5645 && j < sizeof RT5645_LEVELS / sizeof *RT5645_LEVELS; j++)
			if (!strcmp(name, RT5645_LEVELS[j].name))
				set_value(ctl, name, RT5645_LEVELS[j].value);
	}
	if (rt5645 && is_card(mixer, "chtrt5650"))
		set_rt5650(mixer, card);
	if (rt5645) {
		set_jack_outputs(mixer, &RT5645_JACK);
		set_jack_outputs(mixer, &RT5645_MIC_JACK);
	}
	if (rt5659) {
		for (size_t i = 0; i < sizeof RT5659_SEQUENCE / sizeof *RT5659_SEQUENCE; i++)
			set_setting(mixer, &RT5659_SEQUENCE[i]);
		set_jack_outputs(mixer, &RT5659_MIC_JACK);
	}
	if (is_max98090(mixer)) {
		for (size_t i = 0; i < sizeof MAX98090_SEQUENCE / sizeof *MAX98090_SEQUENCE; i++)
			set_setting(mixer, &MAX98090_SEQUENCE[i]);
		set_jack_outputs(mixer, &MAX98090_MIC_JACK);
	}
}

/*
 * A desktop codec with a front and a rear microphone jack and a line in (a Realtek ALC897, #342) records
 * through one converter, and its "Input Source" enum (Rear Mic, Front Mic, Line) picks the jack. The kernel
 * switches that source by itself only when every input is a microphone (hda_generic's auto-mic, which a line
 * in turns off), so it stayed on its first item and a microphone in the front jack recorded silence.
 * "pc-mixer CARD jacks" follows the jacks: the source becomes the microphone that is plugged in, the one plugged
 * in last when there are several (the front one when both are in at the start), and goes back to the item it
 * found when the one in use is pulled and no other is in. Each microphone item is followed through its
 * "<item> Jack" control, read on the card's control events (as HdmiAudioJackObserver does for the HDMI
 * jacks); every source enum of that name gets the item (one per capture converter). It runs until the card
 * goes away, and starts over when the card's controls are made again (a codec driver bound late). A card
 * with no such enum, or with neither an internal microphone item nor a microphone item that has a jack control,
 * returns at once untouched.
 *
 * A microphone jack can have no presence detection (an ALC662's front one: Misc = NO_PRESENCE in its pin's default,
 * so the kernel makes no "Front Mic Jack"). Such an item is not followed, and the source stayed on the rear
 * microphone, which is known to be out, while a microphone in the front jack recorded silence. On a card with no
 * internal microphone, while no followed jack is in, the source becomes that item (the front one when there are
 * several). A jack that cannot say it is in never takes the place of a microphone that is always there: on a card
 * with an internal microphone item ("Internal Mic") that item is the source while no followed jack is in.
 *
 * The kernel starts the enum on its first item, and the internal microphone is seldom first: the parser orders the
 * microphones by pin, headset before headphone, and one with a boost before one without (compare_input_type), so a
 * Realtek headset jack on pin 0x19 comes before an internal microphone on 0x1b or a DMIC on 0x12. Its auto-mic,
 * which would pick the internal microphone, is off as soon as one microphone jack has no presence detection
 * (check_auto_mic_availability), and a Realtek headset microphone pin seldom has any (ALC256_FIXUP_ASUS_MIC_NO_PRESENCE
 * and the other headset fixups mark it NO_PRESENCE: "Headset Mic Phantom Jack", no "Headset Mic Jack"). With no
 * followed jack the source stayed on "Headset Mic" with nothing plugged in, and Android's built-in microphone
 * recorded a click and then static (#701: an ASUS VivoBook 15's ALC256). On Linux alsactl's init (init/default) and
 * the sound server's internal microphone port select "Internal Mic" the same way. "Headset Mic" is never selected
 * without a followed jack (the Realtek headset mode follows it).
 *
 * "Headphone Mic" is not a microphone jack (#387: a Dell's ALC3235, a Realtek ALC293 with a headset jack). It is
 * the headphone pin used as an input, and "Headphone Mic Jack" is the headphone jack's own detection (the kernel
 * names the headphone pin's jack after that input, snd_hda_jack_add_kctls). Selecting it turns the headphone pin
 * into an input: hda_generic's hp-mic does it, and the Realtek driver's headset mode goes to MIC
 * (alc_update_headset_mode), the headphone output stops and the speakers lose their auto-mute, so sound came out of
 * the speakers and the headphones or out of neither. A headset in that jack records through "Headset Mic" (the
 * driver's HEADSET mode, where the headphone pin stays an output), so the jack selects "Headset Mic" when the enum
 * has it and is not followed when it has not; "Headphone Mic" itself is never selected.
 */
#define MAX_SELECTS 4
#define MAX_MICS 8

struct mic {
	const char *item;	/* the item whose "<item> Jack" is followed */
	const char *source;	/* the item selected when that jack is plugged in */
	struct mixer_ctl *jack;
	int plugged;
};

struct mic_jacks {
	struct mixer_ctl *selects[MAX_SELECTS];
	unsigned num_selects;
	struct mic mics[MAX_MICS];
	unsigned num_mics;
	const char *undetected;	/* the microphone item without presence detection, selected while no jack is in */
	const char *internal;	/* the internal microphone item, selected while no jack is in */
};

/* The source selected when pc-mixer started, for when no microphone is left. */
static char first_source[64];

static const char HEADPHONE_MIC[] = "Headphone Mic";
static const char HEADSET_MIC[] = "Headset Mic";

static int is_source_select(struct mixer_ctl *ctl)
{
	const char *name = mixer_ctl_get_name(ctl);
	return name && mixer_ctl_get_type(ctl) == MIXER_CTL_TYPE_ENUM &&
		(!strcmp(name, "Input Source") || !strcmp(name, "Capture Source"));
}

static int has_item(struct mixer_ctl *select, const char *item)
{
	for (unsigned i = 0; i < mixer_ctl_get_num_enums(select); i++) {
		const char *name = mixer_ctl_get_enum_string(select, i);
		if (name && !strcmp(name, item))
			return 1;
	}
	return 0;
}

/* The item to select when the jack of a microphone item is plugged in: the headphone jack's is the headset's. */
static const char *source_of(struct mixer_ctl *select, const char *item)
{
	if (strcmp(item, HEADPHONE_MIC))
		return item;
	return has_item(select, HEADSET_MIC) ? HEADSET_MIC : NULL;
}

static int is_front(const char *item)
{
	return strstr(item, "Front") != NULL;
}

static int is_internal(const char *item)
{
	return strstr(item, "Internal") || !strncmp(item, "Int ", 4);
}

/* Whether a followed jack selects the item (Headset Mic is the Headphone Mic jack's). */
static int is_followed(const struct mic_jacks *jacks, const char *item)
{
	for (unsigned i = 0; i < jacks->num_mics; i++)
		if (!strcmp(jacks->mics[i].source, item))
			return 1;
	return 0;
}

/*
 * The microphone item that has no jack control: the front one when there are several. None on a card with an
 * internal microphone, whose item (jacks->internal) is the source while no jack is in.
 */
static void find_undetected_mic(struct mic_jacks *jacks)
{
	for (unsigned i = 0; i < mixer_ctl_get_num_enums(jacks->selects[0]); i++) {
		const char *item = mixer_ctl_get_enum_string(jacks->selects[0], i);
		if (!item || !strstr(item, "Mic"))
			continue;
		if (is_internal(item)) {
			jacks->undetected = NULL;
			jacks->internal = item;
			return;
		}
		if (!strcmp(item, HEADPHONE_MIC) || !strcmp(item, HEADSET_MIC) || is_followed(jacks, item))
			continue;
		if (!jacks->undetected || (is_front(item) && !is_front(jacks->undetected)))
			jacks->undetected = item;
	}
}

static void add_mic(struct mixer *mixer, struct mic_jacks *jacks, const char *item)
{
	char name[64];
	struct mixer_ctl *jack;
	const char *source;
	if (!item || !strstr(item, "Mic") || jacks->num_mics == MAX_MICS)
		return;
	source = source_of(jacks->selects[0], item);
	snprintf(name, sizeof name, "%s Jack", item);
	jack = mixer_get_ctl_by_name(mixer, name);
	if (source && jack && mixer_ctl_get_type(jack) == MIXER_CTL_TYPE_BOOL)
		jacks->mics[jacks->num_mics++] = (struct mic){ item, source, jack, is_plugged(jack) };
}

static int find_mic_jacks(struct mixer *mixer, struct mic_jacks *jacks)
{
	memset(jacks, 0, sizeof *jacks);
	for (unsigned i = 0; i < mixer_get_num_ctls(mixer); i++) {
		struct mixer_ctl *ctl = mixer_get_ctl(mixer, i);
		if (is_source_select(ctl) && jacks->num_selects < MAX_SELECTS)
			jacks->selects[jacks->num_selects++] = ctl;
	}
	if (!jacks->num_selects)
		return 0;
	for (unsigned i = 0; i < mixer_ctl_get_num_enums(jacks->selects[0]); i++)
		add_mic(mixer, jacks, mixer_ctl_get_enum_string(jacks->selects[0], i));
	find_undetected_mic(jacks);
	return jacks->num_mics > 0 || jacks->internal;
}

static const char *selected_source(const struct mic_jacks *jacks)
{
	int value = mixer_ctl_get_value(jacks->selects[0], 0);
	return value < 0 ? NULL : mixer_ctl_get_enum_string(jacks->selects[0], (unsigned)value);
}

static void select_source(const struct mic_jacks *jacks, const char *item)
{
	const char *now = selected_source(jacks);
	if (!item || !*item || !strcmp(item, HEADPHONE_MIC) || (now && !strcmp(now, item)))
		return;
	for (unsigned i = 0; i < jacks->num_selects; i++)
		if (mixer_ctl_set_enum_by_string(jacks->selects[i], item))
			printf("%s %u: %s not set\n", mixer_ctl_get_name(jacks->selects[i]), i, item);
	printf("%s = %s\n", mixer_ctl_get_name(jacks->selects[0]), item);
}

/* The microphone to record from among those plugged in: the front one, or else the first. NULL with none. */
static const struct mic *plugged_mic(const struct mic_jacks *jacks)
{
	const struct mic *found = NULL;
	for (unsigned i = 0; i < jacks->num_mics; i++) {
		const struct mic *mic = &jacks->mics[i];
		if (!mic->plugged)
			continue;
		if (is_front(mic->item))
			return mic;
		if (!found)
			found = mic;
	}
	return found;
}

static int is_plugged_item(const struct mic_jacks *jacks, const char *item)
{
	for (unsigned i = 0; i < jacks->num_mics; i++)
		if (jacks->mics[i].plugged && !strcmp(jacks->mics[i].source, item))
			return 1;
	return 0;
}

/*
 * With no followed jack in, the internal microphone item is selected, or else the microphone item without presence
 * detection, if the card has one.
 */
static void select_idle_source(const struct mic_jacks *jacks)
{
	if (jacks->internal) {
		printf("no microphone jack is in: %s\n", jacks->internal);
		select_source(jacks, jacks->internal);
		return;
	}
	if (!jacks->undetected)
		return;
	printf("no microphone jack is in: %s, which has no presence detection\n", jacks->undetected);
	select_source(jacks, jacks->undetected);
}

/*
 * The first time, a plugged-in microphone is selected (the front one when both are in), or else the internal
 * microphone, or else the microphone without presence detection. After the card's controls were made again, a
 * microphone that is still selected and plugged in stays.
 */
static void select_at_start(const struct mic_jacks *jacks)
{
	const char *now = selected_source(jacks);
	const struct mic *mic = plugged_mic(jacks);
	printf("%s = %s, microphone jacks:", mixer_ctl_get_name(jacks->selects[0]), now ? now : "?");
	for (unsigned i = 0; i < jacks->num_mics; i++)
		printf(" %s %s", jacks->mics[i].item, jacks->mics[i].plugged ? "in" : "out");
	if (jacks->undetected)
		printf(", no presence detection: %s", jacks->undetected);
	printf("\n");
	if (!first_source[0]) {
		if (now)
			snprintf(first_source, sizeof first_source, "%s", now);
	} else if (now && is_plugged_item(jacks, now)) {
		return;
	}
	if (mic)
		select_source(jacks, mic->source);
	else
		select_idle_source(jacks);
}

/*
 * Reads the jacks again after a control event. A microphone just plugged in is selected; when the one in use
 * was pulled out, another one still in is, or else the internal microphone, or else the microphone without presence
 * detection, or else the source found at the start.
 */
static void follow_jacks(struct mic_jacks *jacks)
{
	const char *now = selected_source(jacks);
	const struct mic *newest = NULL;
	int pulled = 0;
	for (unsigned i = 0; i < jacks->num_mics; i++) {
		struct mic *mic = &jacks->mics[i];
		int plugged = is_plugged(mic->jack);
		if (plugged == mic->plugged)
			continue;
		mic->plugged = plugged;
		printf("%s Jack %s\n", mic->item, plugged ? "in" : "out");
		if (plugged && (!newest || is_front(mic->item)))
			newest = mic;
		if (!plugged && now && !strcmp(now, mic->source))
			pulled = 1;
	}
	if (!newest && pulled)
		newest = plugged_mic(jacks);
	if (newest)
		select_source(jacks, newest->source);
	else if (pulled && (jacks->internal || jacks->undetected))
		select_idle_source(jacks);
	else if (pulled)
		select_source(jacks, first_source);
}

/* Whether a control event says the card's controls were removed or added (a codec driver bound again). */
static int is_controls_change(const struct ctl_event *event)
{
	unsigned mask = event->data.elem.mask;
	return event->type == SNDRV_CTL_EVENT_ELEM && (mask == SNDRV_CTL_EVENT_MASK_REMOVE || (mask & SNDRV_CTL_EVENT_MASK_ADD));
}

/*
 * A jack that switches outputs (struct jack_outputs), read on the same control events as the microphone jacks: the
 * headphone jack of an RT5645 or RT5650 picks its speaker or its headphones, and the headset microphone jack of an
 * RT5645 or RT5650 and the headset jack of a Steam Deck's acp5x pick the headset microphone or the internal one.
 */
struct output_jack {
	struct mixer *mixer;
	const struct jack_outputs *outputs;
	struct mixer_ctl *jack;
	int plugged;	/* -1 until the jack was read */
};

/* An RT5645 or RT5650 has two: the headphone jack and the headset microphone jack. */
#define MAX_OUTPUT_JACKS 2

struct output_jacks {
	struct output_jack jacks[MAX_OUTPUT_JACKS];
	unsigned count;
};

static const struct jack_outputs *const RT5645_JACKS[] = { &RT5645_JACK, &RT5645_MIC_JACK, NULL };
static const struct jack_outputs *const ACP5X_JACKS[] = { &ACP5X_JACK, NULL };
static const struct jack_outputs *const RT5659_JACKS[] = { &RT5659_MIC_JACK, NULL };
static const struct jack_outputs *const MAX98090_JACKS[] = { &MAX98090_MIC_JACK, NULL };

static const struct jack_outputs *const *jack_outputs_of(struct mixer *mixer)
{
	if (is_rt5645(mixer))
		return RT5645_JACKS;
	if (is_rt5659(mixer))
		return RT5659_JACKS;
	if (is_max98090(mixer))
		return MAX98090_JACKS;
	return is_card(mixer, "acp5x") ? ACP5X_JACKS : NULL;
}

static int find_output_jacks(struct mixer *mixer, struct output_jacks *output_jacks)
{
	const struct jack_outputs *const *outputs = jack_outputs_of(mixer);
	output_jacks->count = 0;
	for (; outputs && *outputs && output_jacks->count < MAX_OUTPUT_JACKS; outputs++) {
		struct mixer_ctl *jack = jack_ctl(mixer, (*outputs)->jack);
		if (jack)
			output_jacks->jacks[output_jacks->count++] = (struct output_jack){ mixer, *outputs, jack, -1 };
	}
	return output_jacks->count > 0;
}

static void follow_output_jack(struct output_jack *output_jack)
{
	int plugged = is_plugged(output_jack->jack);
	if (plugged == output_jack->plugged)
		return;
	output_jack->plugged = plugged;
	printf("%s %s\n", output_jack->outputs->jack, plugged ? "in" : "out");
	set_outputs(output_jack->mixer, output_jack->outputs, plugged);
}

static void follow_output_jacks(struct output_jacks *output_jacks)
{
	for (unsigned i = 0; i < output_jacks->count; i++)
		follow_output_jack(&output_jacks->jacks[i]);
}

/* Looks for both kinds of jacks: false when the card has neither. */
static int find_jacks(struct mixer *mixer, struct mic_jacks *jacks, struct output_jacks *output_jacks)
{
	int mics = find_mic_jacks(mixer, jacks);
	int outputs = find_output_jacks(mixer, output_jacks);
	return mics || outputs;
}

/* Follows the jacks until the card's controls change (true) or the card goes away (false). */
static int wait_for_jacks(struct mixer *mixer, struct mic_jacks *jacks, struct output_jacks *output_jacks)
{
	struct ctl_event event;
	while (mixer_wait_event(mixer, -1) > 0 && mixer_read_event(mixer, &event) == 0) {
		if (is_controls_change(&event))
			return 1;
		if (jacks->num_mics)
			follow_jacks(jacks);
		follow_output_jacks(output_jacks);
	}
	return 0;
}

/* The controls of a codec driver that binds are made one at a time: wait until none has changed for 1 s. */
static void wait_until_quiet(struct mixer *mixer)
{
	struct ctl_event event;
	while (mixer_wait_event(mixer, 1000) > 0 && mixer_read_event(mixer, &event) == 0)
		;
}

static int follow_card_jacks(unsigned card)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	for (;;) {
		struct mic_jacks jacks;
		struct output_jacks output_jacks;
		int changed;
		struct mixer *mixer = mixer_open(card);
		if (!mixer)
			return 1;
		if (mixer_subscribe_events(mixer, 1) < 0 || !find_jacks(mixer, &jacks, &output_jacks)) {
			mixer_close(mixer);
			return 0;
		}
		if (jacks.num_mics || jacks.internal)
			select_at_start(&jacks);
		follow_output_jacks(&output_jacks);
		changed = wait_for_jacks(mixer, &jacks, &output_jacks);
		if (changed)
			wait_until_quiet(mixer);
		mixer_close(mixer);
		if (!changed)
			return 0;
	}
}

/*
 * An HD Audio codec's DMIC (a pin "[Fixed] Mic" whose connection is digital, as the internal microphone of a Dell Latitude
 * 5290 2-in-1's ALC3253, #517) has no analog boost: the converter's "Capture Volume" is the only gain on its path, and at
 * the top level set above (+30 dB on a Realtek ALC225 family codec) every recording was full of static. It gets +12 dB,
 * the level alsactl's init gives "Capture Volume" on Linux (cvolume in alsa-utils' init/default), read from the control's
 * dB scale, or 75 % of its range, alsactl's fallback, when the control has no dB scale. An analog microphone, whose boost
 * stays where the kernel left it, keeps the top level.
 */
#define DMIC_CAPTURE_CDB 1200	/* +12 dB, in hundredths of a dB */
#define DMIC_CAPTURE_PERCENT 75
#define PIN_CONNECTIVITY_FIXED 2
#define PIN_CONNECTIVITY_BOTH 3
#define PIN_DEVICE_MIC 0xa
#define PIN_CONNECTION_DIGITAL 0x6

static int is_digital_mic(unsigned config)
{
	unsigned connectivity = config >> 30;
	if (connectivity != PIN_CONNECTIVITY_FIXED && connectivity != PIN_CONNECTIVITY_BOTH)
		return 0;
	return ((config >> 20) & 0xf) == PIN_DEVICE_MIC && ((config >> 16) & 0xf) == PIN_CONNECTION_DIGITAL;
}

static int has_digital_mic_in(const char *path)
{
	char line[160];
	unsigned config;
	int found = 0;
	FILE *codec = fopen(path, "re");
	if (!codec)
		return 0;
	while (!found && fgets(line, sizeof line, codec))
		found = sscanf(line, " Pin Default 0x%x:", &config) == 1 && is_digital_mic(config);
	fclose(codec);
	return found;
}

static int has_digital_mic(unsigned card)
{
	char path[48];
	for (unsigned address = 0; address < 16; address++) {
		snprintf(path, sizeof path, "/proc/asound/card%u/codec#%u", card, address);
		if (has_digital_mic_in(path))
			return 1;
	}
	return 0;
}

/* The numid of the card's mixer control NAME (index 0), or 0 when there is none. */
static unsigned find_numid(int fd, const char *name)
{
	struct snd_ctl_elem_list list;
	struct snd_ctl_elem_id *ids;
	unsigned numid = 0;
	memset(&list, 0, sizeof list);
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) < 0 || !list.count)
		return 0;
	ids = calloc(list.count, sizeof *ids);
	if (!ids)
		return 0;
	list.space = list.count;
	list.pids = ids;
	if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_LIST, &list) == 0)
		for (unsigned i = 0; !numid && i < list.used; i++)
			if (ids[i].iface == SNDRV_CTL_ELEM_IFACE_MIXER && !ids[i].index &&
			    !strcmp((const char *)ids[i].name, name))
				numid = ids[i].numid;
	free(ids);
	return numid;
}

/* The dB scale of the card's control NAME: its lowest value is *min_cdb, and each step adds *step_cdb (0.01 dB). */
static int read_db_scale(unsigned card, const char *name, int *min_cdb, int *step_cdb)
{
	char path[32];
	unsigned buffer[2 + 16];
	struct snd_ctl_tlv *tlv = (struct snd_ctl_tlv *)buffer;
	int fd, ok;
	snprintf(path, sizeof path, "/dev/snd/controlC%u", card);
	fd = open(path, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return 0;
	memset(buffer, 0, sizeof buffer);
	tlv->numid = find_numid(fd, name);
	tlv->length = sizeof buffer - sizeof *tlv;
	ok = tlv->numid && ioctl(fd, SNDRV_CTL_IOCTL_TLV_READ, tlv) == 0 &&
	     tlv->tlv[SNDRV_CTL_TLVO_TYPE] == SNDRV_CTL_TLVT_DB_SCALE &&
	     (tlv->tlv[SNDRV_CTL_TLVO_DB_SCALE_MUTE_AND_STEP] & SNDRV_CTL_TLVD_DB_SCALE_MASK);
	close(fd);
	if (!ok)
		return 0;
	*min_cdb = (int)tlv->tlv[SNDRV_CTL_TLVO_DB_SCALE_MIN];
	*step_cdb = (int)(tlv->tlv[SNDRV_CTL_TLVO_DB_SCALE_MUTE_AND_STEP] & SNDRV_CTL_TLVD_DB_SCALE_MASK);
	return 1;
}

static int clamp(int value, int min, int max)
{
	return value < min ? min : value > max ? max : value;
}

static int dmic_capture_value(unsigned card, struct mixer_ctl *ctl, const char *name)
{
	int min = mixer_ctl_get_range_min(ctl), max = mixer_ctl_get_range_max(ctl);
	int min_cdb, step_cdb;
	if (!read_db_scale(card, name, &min_cdb, &step_cdb))
		return min + (max - min) * DMIC_CAPTURE_PERCENT / 100;
	if (DMIC_CAPTURE_CDB <= min_cdb)
		return min;
	return clamp(min + (DMIC_CAPTURE_CDB - min_cdb + step_cdb / 2) / step_cdb, min, max);
}

static void set_dmic_capture(struct mixer *mixer, unsigned card)
{
	struct mixer_ctl *ctl;
	if (!hda_card || !has_digital_mic(card))
		return;
	ctl = mixer_get_ctl_by_name(mixer, "Capture Volume");
	if (ctl && mixer_ctl_get_type(ctl) == MIXER_CTL_TYPE_INT)
		set_value(ctl, "Capture Volume", dmic_capture_value(card, ctl, "Capture Volume"));
}

/*
 * The SOF topologies of Gemini Lake Chromebooks with a DA7219 or a CS42L42 (sof-glk-da7219, sof-glk-da7219-kwd,
 * sof-glk-cs42l42) record the built-in microphones through pipeline 4 ("PIPELINE.4.DMIC0.IN", the DMIC PCM on device
 * 99), and that pipeline's volume, "PGA4.0 4 Master Capture Volume" (-50 to +30 dB), is the only gain of the path. The
 * kernel starts it at 0 dB, and a Lenovo 500e Gen 2's speech reached -43 dBFS RMS with peaks of -15 dBFS (#514): real
 * sound, no offset, the two channels a recording keeps equal, but too low to be heard back. It gets the +12 dB of an
 * HD Audio DMIC. Other topologies with that control (HD Audio, nocodec) have no DMIC PCM on device 99 and keep theirs.
 */
static const char SOF_DMIC_PGA[] = "PGA4.0 4 Master Capture Volume";

static int has_sof_dmic_pcm(unsigned card)
{
	char path[48], line[64];
	int found = 0;
	FILE *info;
	snprintf(path, sizeof path, "/proc/asound/card%u/pcm99c/info", card);
	info = fopen(path, "re");
	if (!info)
		return 0;
	while (!found && fgets(line, sizeof line, info))
		found = !strncmp(line, "id: DMIC", 8);
	fclose(info);
	return found;
}

static void set_sof_dmic_capture(struct mixer *mixer, unsigned card)
{
	struct mixer_ctl *ctl = mixer_get_ctl_by_name(mixer, SOF_DMIC_PGA);
	if (!ctl || mixer_ctl_get_type(ctl) != MIXER_CTL_TYPE_INT || !has_sof_dmic_pcm(card))
		return;
	set_value(ctl, SOF_DMIC_PGA, dmic_capture_value(card, ctl, SOF_DMIC_PGA));
}

/*
 * A Kaby Lake Chromebook on Intel AVS with two MAX98927 speaker amplifiers, an RT5663 headset codec and an RT5514
 * microphone codec (#785: a Google Pixelbook, eve) makes a card for each codec. Each gets the verb of its board's UCM
 * profile, ChromiumOS's own for eve (overlay-eve, ucm-config avs_max98927, avs_rt5663 and avs_rt5514), the profiles
 * that chromebook-ucm-conf (WeirdTreeThing's chromebook-linux-audio) also has for these cards. Only the AVS cards
 * are touched: the card names are those of the AVS machine drivers, new and obsolete.
 */
static int is_avs_board(struct mixer *mixer, const char *name, const char *obsolete_name)
{
	return is_card(mixer, name) || is_card(mixer, obsolete_name);
}

/*
 * The amplifiers play one channel each, at +12 dB (Speaker Volume 3) with the digital level at -1 dB (60), a 6.5 V
 * boost and a 1.7 A current limit. The codec driver's probe leaves both on the mix of the two channels at +18 dB and
 * -2 dB, with a 10 V boost and a 4.1 A limit. The topology's "DSP Volume" stays at its top,
 * 0 dB (kernel/patches 0013): the eve profile leaves it alone. chromebook-ucm-conf's profile gets about the same
 * total (+18 dB, -2 dB and the DSP at -6 dB) with a 3 A limit; ChromiumOS's values are the ones made for these
 * speakers.
 */
static const struct ctl_setting MAX98927_SEQUENCE[] = {
	{ "Left DAI Sel Mux", 0, "Left" }, { "Right DAI Sel Mux", 0, "Right" },
	{ "Left Speaker Volume", 3, NULL }, { "Right Speaker Volume", 3, NULL },
	{ "Left Digital Volume", 60, NULL }, { "Right Digital Volume", 60, NULL },
	{ "Left Spk Switch", 1, NULL }, { "Right Spk Switch", 1, NULL },
	{ "Left Boost Output Voltage", 0, "6.5V" }, { "Right Boost Output Voltage", 0, "6.5V" },
	{ "Left Current Limit", 0, "1.70A" }, { "Right Current Limit", 0, "1.70A" },
};

static void set_max98927(struct mixer *mixer)
{
	if (!is_avs_board(mixer, "AVS I2S MAX98927", "avs_max98927"))
		return;
	for (size_t i = 0; i < sizeof MAX98927_SEQUENCE / sizeof *MAX98927_SEQUENCE; i++)
		set_setting(mixer, &MAX98927_SEQUENCE[i]);
}

/*
 * The RT5663's reset leaves the DAC off the stereo DAC mixer, so the headphones were silent. The verb puts it on,
 * takes the analog DACs from that mixer, records the headset microphone through ADC1 at +9 dB (35), and sets the
 * headphone level to 0 dB: 16 on the first RT5663 version, 15 on the second (its scale starts 1.5 dB higher), read
 * from the control's dB scale. The jack pins stay with the machine driver's jack. chromebook-ucm-conf also mixes the
 * ADC into the left DAC (the headset microphone heard in the left ear) and lowers the DAC to -20 dB; ChromiumOS does
 * neither, and neither is done here.
 */
static const struct ctl_setting RT5663_SEQUENCE[] = {
	{ "STO1 ADC MIXL ADC1 Switch", 1, NULL }, { "ADC Capture Volume", 35, NULL },
	{ "DAC L Mux", 0, "STO DAC MIXL" }, { "DAC R Mux", 0, "STO DAC MIXR" },
	{ "STO1 DAC MIXL DAC L Switch", 1, NULL }, { "STO1 DAC MIXR DAC R Switch", 1, NULL },
};

static const char RT5663_HEADPHONE[] = "Headphone Playback Volume";

static void set_rt5663(struct mixer *mixer, unsigned card)
{
	struct mixer_ctl *headphone;
	int min_cdb, step_cdb;
	if (!is_avs_board(mixer, "AVS I2S ALC5663", "avs_rt5663"))
		return;
	for (size_t i = 0; i < sizeof RT5663_SEQUENCE / sizeof *RT5663_SEQUENCE; i++)
		set_setting(mixer, &RT5663_SEQUENCE[i]);
	headphone = mixer_get_ctl_by_name(mixer, RT5663_HEADPHONE);
	if (!headphone || !read_db_scale(card, RT5663_HEADPHONE, &min_cdb, &step_cdb) || min_cdb >= 0)
		return;
	set_value(headphone, RT5663_HEADPHONE, clamp(-min_cdb / step_cdb, mixer_ctl_get_range_min(headphone),
						     mixer_ctl_get_range_max(headphone)));
}

/*
 * The RT5514's reset leaves its microphones off both recording mixers, and the internal microphone recorded silence.
 * The verb puts them on and sets both ADCs to +24 dB (55).
 */
static const struct ctl_setting RT5514_SEQUENCE[] = {
	{ "ADC1 Capture Volume", 55, NULL }, { "ADC2 Capture Volume", 55, NULL },
	{ "Sto1 ADC MIXL DMIC Switch", 1, NULL }, { "Sto1 ADC MIXR DMIC Switch", 1, NULL },
	{ "Sto2 ADC MIXL DMIC Switch", 1, NULL }, { "Sto2 ADC MIXR DMIC Switch", 1, NULL },
};

static void set_rt5514(struct mixer *mixer)
{
	if (!is_avs_board(mixer, "AVS I2S ALC5514", "avs_rt5514"))
		return;
	for (size_t i = 0; i < sizeof RT5514_SEQUENCE / sizeof *RT5514_SEQUENCE; i++)
		set_setting(mixer, &RT5514_SEQUENCE[i]);
}

int main(int argc, char **argv)
{
	char name[64];
	struct mixer *mixer;
	unsigned card = argc > 1 ? (unsigned)atoi(argv[1]) : 0;
	if (argc > 2 && !strcmp(argv[2], "jacks"))
		return follow_card_jacks(card);
	mixer = mixer_open(card);
	if (!mixer)
		return fprintf(stderr, "pc-mixer: no mixer on card %s\n", argc > 1 ? argv[1] : "0"), 1;
	if (argc > 2 && !strcmp(argv[2], "digital")) {
		set_digital(mixer);
		mixer_close(mixer);
		return 0;
	}
	hda_card = is_hda_card(card);
	for (size_t i = 0; i < sizeof OUTPUTS / sizeof *OUTPUTS; i++) {
		snprintf(name, sizeof name, "%s Playback Switch", OUTPUTS[i]);
		set_all(mixer, name, 0);
		snprintf(name, sizeof name, "%s Playback Volume", OUTPUTS[i]);
		set_all(mixer, name, 1);
	}
	for (size_t i = 0; i < sizeof CAPTURES / sizeof *CAPTURES; i++) {
		snprintf(name, sizeof name, "%sCapture Switch", CAPTURES[i]);
		set_all(mixer, name, 0);
		snprintf(name, sizeof name, "%sCapture Volume", CAPTURES[i]);
		set_all(mixer, name, 1);
	}
	set_dmic_capture(mixer, card);
	set_sof_dmic_capture(mixer, card);
	set_all(mixer, "Dmic0 Capture Switch", 0);
	set_digital(mixer);
	set_soundwire(mixer);
	set_amplifier_channels(mixer);
	set_acp5x(mixer);
	check_acp5x_dsps(mixer, card);
	set_sst(mixer, card);
	set_es8316(mixer);
	set_da7219(mixer);
	set_cs42l42(mixer);
	set_ssm4567(mixer);
	set_max98927(mixer);
	set_rt5663(mixer, card);
	set_rt5514(mixer);
	if (!touched)
		set_by_suffix(mixer);
	printf("%u controls\n", mixer_get_num_ctls(mixer));
	mixer_close(mixer);
	return 0;
}
