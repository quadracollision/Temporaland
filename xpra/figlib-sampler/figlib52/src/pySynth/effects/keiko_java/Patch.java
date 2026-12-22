package dev.keiko;

/** Effect metadata extracted from Keiko's project model. */
final class Patch {
    static final class Param {
        final String label, unit;
        final double min, max, initial;
        final boolean whole, log;

        Param(String label, double min, double max, double initial, String unit, boolean whole, boolean log) {
            this.label = label;
            this.min = min;
            this.max = max;
            this.initial = initial;
            this.unit = unit;
            this.whole = whole;
            this.log = log;
        }

        double fromPosition(double position) {
            double value = log ? min * Math.pow(max / min, position) : min + (max - min) * position;
            return whole ? Math.round(value) : value;
        }

        double toPosition(double value) {
            return log ? Math.log(value / min) / Math.log(max / min) : (value - min) / (max - min);
        }
    }

    static Param p(String label, double min, double max, double initial, String unit) {
        return new Param(label, min, max, initial, unit, false, false);
    }

    static Param integer(String label, int min, int max, int initial, String unit) {
        return new Param(label, min, max, initial, unit, true, false);
    }

    static Param log(String label, double min, double max, double initial, String unit) {
        return new Param(label, min, max, initial, unit, false, true);
    }

    interface Type {
        Param[] params();
    }

    enum Fx implements Type {
        LOWPASS("Low-pass", cutoff(2700), q()),
        HIGHPASS("High-pass", cutoff(150), q()),
        BANDPASS("Band-pass", cutoff(1200), q()),
        NOTCH("Notch", cutoff(1000), q()),
        ALLPASS("All-pass", cutoff(1200), q()),
        PEAK("Parametric EQ", cutoff(1800), q(), p("Gain", -24, 24, 6, " dB")),
        LOWSHELF("Low shelf", cutoff(250), p("Gain", -24, 24, 6, " dB")),
        HIGHSHELF("High shelf", cutoff(4300), p("Gain", -24, 24, 6, " dB")),
        LADDER("Driven ladder filter", cutoff(2500), p("Resonance", 0, .96, .35, ""), gain(1.5)),
        AUTO_WAH("Envelope wah", cutoff(420), p("Sweep", 0, 5, 2.4, " oct"), q(), log("Response", .5, 180, 25, " ms")),
        FORMANT("Vowel filter", p("Vowel A → U", 0, 1, .25, ""), p("Resonance", .5, 10, 4, "")),
        COMB("Comb filter", log("Frequency", 28, 3500, 220, " Hz"), feedback(.6), p("Damping", 0, .97, .3, "")),
        RESONATOR("Chord resonator", log("Root", 28, 1200, 110, " Hz"), p("Third", 0, 12, 7, " st"), p("Top", 0, 24, 12, " st"), feedback(.76)),
        SOFT_CLIP("Soft saturation", gain(2.6)),
        HARD_CLIP("Hard clipping", gain(2.4)),
        TUBE("Asymmetric tube", gain(2.8), p("Bias", -.85, .85, .32, "")),
        TAPE("Tape saturation", gain(2.4), cutoff(8500), p("Bias", -.5, .5, .13, "")),
        RECTIFY("Rectifier", gain(1.7), p("Full wave", 0, 1, 1, "")),
        FUZZ("Fuzz", gain(8), p("Gate", 0, .8, .04, ""), cutoff(4800)),
        WAVEFOLD("Wavefolder", gain(3), p("Bias", -1, 1, .08, "")),
        BITCRUSH("Bit crusher", integer("Bits", 1, 16, 8, "")),
        DECIMATE("Sample rate reducer", log("Rate", 90, 45000, 7500, " Hz")),
        DELAY("Stereo delay", time(275), feedback(.48), p("Spread", 0, .55, .16, ""), p("Damping", 0, .97, .28, "")),
        PING_PONG("Ping-pong delay", time(260), feedback(.53), p("Damping", 0, .97, .32, "")),
        MULTITAP("Multi-tap echo", time(160), p("Decay", .05, .98, .6, ""), integer("Taps", 2, 8, 5, "")),
        ROOM("Room reverb", p("Size", .22, 2.6, .7, ""), p("Decay", .05, .98, .72, ""), p("Damping", 0, .95, .45, "")),
        HALL("Hall reverb", p("Size", .4, 3.8, 1.8, ""), p("Decay", .05, .98, .87, ""), p("Damping", 0, .95, .32, "")),
        PLATE("Plate reverb", p("Size", .25, 2.6, 1.1, ""), p("Decay", .05, .98, .8, ""), p("Damping", 0, .95, .2, "")),
        SPRING("Spring reverb", p("Size", .25, 2.6, .9, ""), p("Decay", .05, .98, .76, ""), p("Damping", 0, .95, .37, "")),
        CHORUS("Chorus", rate(.4), p("Depth", .2, 15, 4.5, " ms"), p("Base", 5, 35, 15, " ms")),
        FLANGER("Flanger", rate(.27), p("Depth", .1, 5, 2, " ms"), feedback(.53)),
        VIBRATO("Vibrato", rate(5.4), p("Depth", .1, 7, 2.1, " ms")),
        PHASER("Phaser", rate(.38), p("Depth", 0, 1, .78, ""), feedback(.46), integer("Stages", 2, 12, 6, "")),
        TREMOLO("Tremolo", rate(5.2), p("Depth", 0, 1, .72, ""), p("Shape", 0, 1, .15, "")),
        AUTOPAN("Auto-pan", rate(1.1), p("Depth", 0, 1, .79, "")),
        RING("Ring modulation", log("Rate", .2, 6000, 70, " Hz"), p("Stereo phase", 0, 180, 60, "°")),
        FREQ_SHIFT("Frequency shifter", p("Shift", -2000, 2000, 45, " Hz")),
        HAAS("Stereo microdelay", p("Delay", -35, 35, 12, " ms")),
        WIDTH("Stereo width", p("Width", 0, 2.5, 1.5, "×")),
        COMPRESS("Compressor", threshold(-19), p("Ratio", 1, 24, 4, ":1"), log("Attack", .2, 120, 12, " ms"), log("Release", 8, 900, 100, " ms"), p("Makeup", 0, 20, 4, " dB")),
        LIMIT("Limiter", threshold(-3), log("Release", 5, 500, 70, " ms")),
        GATE("Noise gate", threshold(-34), log("Release", 4, 600, 85, " ms")),
        EXPAND("Downward expander", threshold(-28), p("Ratio", 1, 8, 2, ":1"), log("Release", 4, 600, 85, " ms")),
        TRANSIENT("Transient shaper", p("Attack", -1, 1, .55, ""), p("Sustain", -1, 1, -.19, ""), log("Time", 2, 90, 22, " ms")),
        REVERSE("Reverse"),
        STUTTER("Stutter", log("Slice", 12, 1000, 125, " ms"), integer("Repeats", 2, 16, 4, "")),
        GRANULAR("Granular pitch shift", p("Shift", -24, 24, 7, " st"), log("Window", 18, 180, 70, " ms")),
        LOFI("Wow and flutter", rate(.65), p("Wow", 0, 6, 2, " ms"), p("Flutter", 0, 2, .4, " ms"), cutoff(7000)),
        FADE("Fade / trim", p("Fade in", 0, 1, .1, ""), p("Fade out", 0, 1, .3, "")),
        GAIN("Gain / polarity", p("Gain", -36, 24, -3, " dB"), integer("Invert", 0, 1, 0, "")),
        CABINET("Speaker cabinet", cutoff(3900), p("Body", 0, 1, .66, ""), p("Mic distance", 0, 1, .24, "")),
        DEESS("De-esser", cutoff(5500), threshold(-26), p("Reduction", 0, 24, 9, " dB"), log("Release", 10, 250, 62, " ms")),
        EXCITER("Harmonic exciter", cutoff(2300), gain(5), p("Amount", 0, 1, .49, "")),
        DIFFUSER("Diffuser", p("Size", .12, 4, .93, ""), p("Diffusion", 0, .94, .69, "")),
        ROTATE("Stereo rotation", p("Angle", -180, 180, 33, "°")),
        SIDE_EQ("Side-channel EQ", cutoff(620), p("Gain", -24, 24, -7, " dB")),
        DUCK("Rhythmic ducking", log("Tempo", 30, 320, 127, " BPM"), p("Depth", 0, 1, .65, ""), p("Shape", .15, 6, .65, "")),
        SMEAR("Spectral blur", p("Blur", .04, 1, .52, ""), integer("Window", 0, 3, 2, ""), p("Diffusion", 0, 1, .49, "")),
        FREEZE("Spectral freeze", p("Capture", .005, .95, .14, ""), integer("Window", 0, 3, 2, ""), p("Decay", 0, 1, .18, "")),
        REVERSE_REVERB("Reverse reverb", p("Size", .4, 3.8, 1.65, ""), p("Decay", .05, .98, .85, ""), p("Damping", 0, .95, .41, "")),
        HW_SPACE_ECHO("RE-201-style tape echo", time(174), feedback(.52), integer("Heads (mask)", 1, 7, 7, ""), p("Flutter", 0, 1, .32, ""), p("Spring", 0, 1, .28, ""), gain(1.8)),
        HW_BINSON("Echorec-style drum echo", time(103), feedback(.57), integer("Heads (mask)", 1, 15, 11, ""), p("Drift", 0, 1, .24, ""), gain(1.9)),
        HW_BBD("BBD analog delay", time(210), feedback(.48), cutoff(4500), p("Clock drift", 0, 1, .26, ""), gain(1.35)),
        HW_JUNO_CHORUS("Juno-style stereo chorus", integer("Mode", 1, 3, 2, ""), p("Depth", 0, 1, .75, ""), p("Noise", 0, 1, .07, "")),
        HW_DIMENSION("Dimension-style stereo chorus", integer("Mode", 1, 4, 3, ""), p("Spread", 0, 1, .83, ""), p("Motion", 0, 1, .71, "")),
        HW_ENSEMBLE("Three-line string ensemble", rate(.62), p("Depth", .1, 12, 4.8, " ms"), p("Fast modulation", 0, 1, .59, "")),
        HW_PHASE90("Four-stage pedal phaser", rate(.73), p("Sweep", 0, 1, .67, ""), feedback(.42), gain(1.18)),
        HW_ELECTRIC_FLANGE("BBD pedal flanger", rate(.28), p("Range", .1, 8, 3, " ms"), feedback(.7), p("Manual", 1, 17, 6.5, " ms")),
        HW_GATE_ROOM("1980s gated studio room", p("Size", .2, 3.1, 1.1, ""), log("Gate time", 20, 1200, 230, " ms"), p("Damping", 0, .95, .43, ""), p("Early diffusion", 0, 1, .65, "")),
        HW_RACK_HALL("Early digital rack hall", p("Size", .4, 3.8, 1.64, ""), p("Decay", .2, .98, .86, ""), p("Damping", 0, .95, .39, ""), integer("DAC bits", 8, 16, 12, "")),
        HW_SP1200("SP-1200-style converter", p("Tuning", -24, 12, -5, " st"), cutoff(8050), gain(1.44), p("Filter character", 0, 1, .48, "")),
        HW_MPC60("MPC60-style converter", p("Tuning", -24, 12, -4, " st"), cutoff(13500), p("Pre-emphasis", 0, 1, .65, ""), gain(1.31)),
        HW_AMIGA("Amiga-style 8-bit DAC", log("Clock", 800, 57600, 13980, " Hz"), p("Filter", 0, 1, .47, ""), gain(1.36)),
        HW_1176("1176-style FET compressor", gain(2.4), p("Ratio", 2, 20, 8, ":1"), log("Attack", .02, 1.2, .18, " ms"), log("Release", 40, 1200, 130, " ms"), p("Output", -18, 18, .8, " dB")),
        HW_LA2A("LA-2A-style opto leveler", p("Reduction", 0, 1, .64, ""), p("Gain", -12, 18, 2, " dB"), p("Tube color", 0, 1, .38, "")),
        HW_VCA_BUS("Console VCA bus comp", threshold(-14), p("Ratio", 1.5, 12, 4, ":1"), log("Attack", .1, 80, 10, " ms"), log("Release", 30, 2000, 180, " ms"), log("Detector HP", 20, 400, 95, " Hz")),
        HW_VARIMU("Vari-mu tube compressor", gain(1.9), p("Amount", 0, 1, .56, ""), log("Recovery", 70, 2500, 340, " ms"), p("Bias", -.5, .5, .11, "")),
        HW_PULTEC("Pultec-style passive EQ", log("Low band", 18, 120, 52, " Hz"), p("Low boost", 0, 15, 6, " dB"), p("Low cut", 0, 20, 3.8, " dB"), log("Air band", 2200, 17000, 8600, " Hz"), p("Air boost", 0, 18, 6.2, " dB")),
        HW_CONSOLE("Class-A transformer preamp", gain(2.1), p("Iron", 0, 1, .47, ""), p("Bias", -.8, .8, .18, ""), cutoff(12000)),
        HW_TAPE_MACHINE("Reel-to-reel tape", gain(2.1), p("Speed", 7.5, 30, 15, " ips"), p("Bias", -.65, .65, .14, ""), p("Wear", 0, 1, .29, "")),
        HW_TUBE_AMP("Valve amp and speaker", gain(4), p("Bias", -.65, .65, .18, ""), p("Sag", 0, 1, .48, ""), cutoff(5200), p("Cabinet", 0, 1, .63, "")),
        HW_DIODE_FILTER("Acid diode ladder", cutoff(1120), p("Resonance", 0, 1, .62, ""), gain(2.25)),
        HW_TRANSISTOR_FILTER("Transistor ladder", cutoff(1350), p("Resonance", 0, 1, .51, ""), gain(2.1)),
        HW_DUAL_VCF("Korg-35-style dual VCF", log("High-pass", 20, 5000, 230, " Hz"), cutoff(2300), p("Peak", 0, 1, .59, ""), gain(2.5)),
        HW_EP3("EP-3-style tape echo", time(210), feedback(.45), p("Wear", 0, 1, .48, ""), gain(1.84), cutoff(6200)),
        HW_MEMORYMAN("Memory Man-style modulated BBD", log("Time", 10, 550, 281, " ms"), feedback(.56), p("Depth", 0, 1, .58, ""), integer("Vibrato", 0, 1, 0, ""), gain(1.44)),
        HW_CE1("CE-1-style ensemble pedal", integer("Vibrato", 0, 1, 0, ""), rate(.91), p("Depth", 0, 1, .61, ""), gain(1.95)),
        HW_H910("H910-style pitch and feedback", p("Shift", -12, 12, 4.4, " st"), log("Delay", 2, 120, 35, " ms"), feedback(.48), p("Splice", 0, 1, .58, "")),
        HW_H949("H949-style micropitch", p("Shift", -24, 24, -3.7, " st"), log("Delay", 3, 360, 81, " ms"), feedback(.36), p("Splice", 0, 1, .17, "")),
        HW_EMT140("EMT 140-style steel plate", p("Decay", .2, .98, .81, ""), p("Damping", 0, 1, .46, ""), p("Tension", .3, 2.8, 1.09, ""), log("Input HP", 18, 1200, 128, " Hz")),
        HW_EMT250("EMT 250-style digital reverb", p("Decay", .2, .98, .78, ""), p("Low decay", 0, 1, .55, ""), p("High decay", 0, 1, .39, ""), p("Predelay", 0, 130, 28, " ms")),
        HW_224("224-style modulated hall", p("Size", .4, 3.8, 1.9, ""), p("Decay", .2, .98, .82, ""), p("Damping", 0, .95, .38, ""), p("Motion", 0, 1, .61, "")),
        HW_RMX16("RMX16-style nonlinear reverb", log("Gate", 20, 850, 270, " ms"), p("Bloom", 0, 1, .67, ""), p("Damping", 0, 1, .38, ""), p("Predelay", 0, 140, 33, " ms")),
        HW_RAT("RAT-style diode distortion", gain(6.7), cutoff(3200), p("Filter body", 0, 1, .56, ""), p("Level", -18, 12, -2, " dB")),
        HW_MUFF("Big Muff-style dual clip fuzz", gain(8), p("Tone", 0, 1, .49, ""), p("Sustain", 0, 1, .56, ""), p("Level", -18, 12, -2, " dB")),
        HW_KLON("Centaur-style blended overdrive", gain(4.4), p("Drive blend", 0, 1, .56, ""), cutoff(4100), p("Level", -18, 12, .78, " dB")),
        HW_API550("550A-style proportional-Q EQ", log("Low band", 30, 400, 200, " Hz"), p("Low gain", -12, 12, 3, " dB"), log("Mid band", 300, 7000, 1200, " Hz"), p("Mid gain", -12, 12, -3.4, " dB"), log("High band", 3000, 18000, 8000, " Hz"), p("High gain", -12, 12, 4, " dB")),
        HW_1073("1073-style transformer EQ", gain(1.55), log("Low shelf", 30, 250, 110, " Hz"), p("Bass gain", -14, 14, 4, " dB"), log("Mid band", 320, 7200, 1600, " Hz"), p("Mid gain", -15, 15, 3.8, " dB"), p("Air gain", -14, 14, 4.9, " dB")),
        HW_DBX160("160-style RMS compressor", threshold(-17), p("Ratio", 1, 20, 5.8, ":1"), p("Output", -18, 18, 2.3, " dB")),
        HW_DYNACOMP("Dyna Comp-style OTA pedal", p("Sensitivity", 0, 1, .71, ""), p("Output", -18, 18, 3.9, " dB"), p("Tone", 0, 1, .5, "")),
        HW_PEDAL_TS808("Ibanez TS808-style overdrive", gain(4.8), p("Tone", 0, 1, .57, ""), p("Level", -18, 18, .6, " dB")),
        HW_PEDAL_SD1("Boss SD-1-style asymmetric drive", gain(4.9), p("Tone", 0, 1, .51, ""), p("Level", -18, 18, .4, " dB")),
        HW_PEDAL_DS1("Boss DS-1-style distortion", gain(8.7), p("Tone", 0, 1, .45, ""), p("Level", -18, 18, -2.1, " dB")),
        HW_PEDAL_BD2("Boss BD-2-style blues drive", gain(4.6), p("Tone", 0, 1, .57, ""), p("Level", -18, 18, .9, " dB")),
        HW_PEDAL_HM2("Boss HM-2-style chainsaw", gain(10.8), p("Low color", 0, 1, .88, ""), p("High color", 0, 1, .94, ""), p("Level", -18, 18, -2, " dB")),
        HW_PEDAL_MT2("Boss MT-2-style metal EQ drive", gain(12), p("Low", -15, 15, 5, " dB"), p("High", -15, 15, 3, " dB"), log("Mid frequency", 170, 6000, 730, " Hz"), p("Mid gain", -18, 18, -6, " dB"), p("Level", -18, 18, -2.5, " dB")),
        HW_PEDAL_FUZZFACE("Fuzz Face-style transistor fuzz", gain(7.2), p("Bias", -.7, .7, .2, ""), p("Cleanup", 0, 1, .39, ""), p("Level", -18, 18, -2, " dB")),
        HW_PEDAL_BENDER("Tone Bender MkII-style fuzz", gain(9.1), p("Bias", -.7, .7, -.18, ""), p("Attack", 0, 1, .64, ""), p("Level", -18, 18, -2.4, " dB")),
        HW_PEDAL_OCTAVIA("Octavia-style octave fuzz", gain(6.1), p("Octave", 0, 1, .75, ""), p("Tone", 0, 1, .49, ""), p("Level", -18, 18, -2.9, " dB")),
        HW_PEDAL_SUPERFUZZ("Univox Super-Fuzz-style octave fuzz", gain(9.6), p("Octave", 0, 1, .65, ""), p("Scoop", 0, 1, .75, ""), p("Level", -18, 18, -2.6, " dB")),
        HW_PEDAL_OCD("OCD-style MOSFET drive", gain(5.8), p("Tone", 0, 1, .44, ""), integer("High peak", 0, 1, 1, ""), p("Level", -18, 18, -.7, " dB")),
        HW_PEDAL_DOD250("DOD 250-style preamp drive", gain(4.3), p("Bass", 0, 1, .61, ""), p("Level", -18, 18, .21, " dB")),
        HW_PEDAL_CRYBABY("Cry Baby-style wah", p("Treadle", 0, 1, .43, ""), p("Sweep", 0, 1, .53, ""), rate(.65), p("Q", .55, 12, 4.9, "")),
        HW_PEDAL_QTRON("Q-Tron-style envelope filter", p("Sensitivity", .2, 8, 3.3, "×"), p("Range", 0, 1, .68, ""), p("Q", .65, 14, 5.1, ""), integer("Down sweep", 0, 1, 0, ""), integer("Filter mode", 0, 2, 1, "")),
        HW_PEDAL_UNIVIBE("Uni-Vibe-style lamp phaser", rate(1.31), p("Intensity", 0, 1, .69, ""), integer("Vibrato", 0, 1, 0, "")),
        HW_PEDAL_SMALLSTONE("Small Stone-style OTA phaser", rate(.81), integer("Color", 0, 1, 1, ""), p("Sweep", 0, 1, .75, "")),
        HW_PEDAL_SMALLCLONE("Small Clone-style BBD chorus", rate(.9), integer("Deep", 0, 1, 1, ""), p("Tone", 0, 1, .68, "")),
        HW_PEDAL_MISTRESS("Electric Mistress-style flanger", rate(.37), p("Range", 0, 1, .72, ""), feedback(.43), integer("Filter matrix", 0, 1, 0, "")),
        HW_PEDAL_VB2("Boss VB-2-style pitch vibrato", rate(4.55), p("Depth", 0, 1, .64, ""), log("Rise time", 8, 1100, 110, " ms")),
        HW_PEDAL_DM2("Boss DM-2-style BBD delay", log("Delay", 20, 300, 190, " ms"), feedback(.48), p("Darkness", 0, 1, .68, "")),
        HW_PEDAL_DD3("Boss DD-3-style digital delay", log("Delay", 12, 800, 291, " ms"), feedback(.47), p("DAC color", 0, 1, .63, "")),
        HW_PEDAL_RV2("Boss RV-2-style digital reverb", p("Decay", .15, .98, .71, ""), p("Tone", 0, 1, .44, ""), integer("Mode", 0, 2, 1, "")),
        HW_PEDAL_TR2("Boss TR-2-style tremolo", rate(4.87), p("Depth", 0, 1, .66, ""), p("Square blend", 0, 1, .44, "")),
        HW_PEDAL_WHAMMY("Whammy-style pitch treadle", p("Shift", -24, 36, 12, " st"), p("Treadle", 0, 1, .57, ""), p("Sweep", -1, 1, .44, ""), log("Window", 15, 130, 53, " ms")),
        HW_PEDAL_FREEZE("EHX Freeze-style sustain", p("Capture", .005, .95, .11, ""), integer("Window", 0, 3, 2, ""), p("Decay", 0, 1, .07, "")),
        HW_PEDAL_FOXX("Foxx Tone Machine-style octave fuzz", gain(7.9), p("Tone", 0, 1, .53, ""), integer("Octave", 0, 1, 1, ""), p("Level", -18, 18, -2.6, " dB")),
        VST_MDA_OVERDRIVE("mda Overdrive", p("Drive", 0, 1, .63, ""), p("Muffle", 0, 1, .31, ""), p("Output", -18, 18, .4, " dB")),
        VST_MDA_BANDISTO("mda Bandisto", p("Low drive", 0, 1, .41, ""), p("Mid drive", 0, 1, .67, ""), p("High drive", 0, 1, .52, ""), log("Low crossover", 60, 1200, 280, " Hz"), log("High crossover", 850, 17000, 2700, " Hz"), integer("Valve", 0, 1, 0, "")),
        VST_MDA_RINGMOD("mda RingMod", log("Carrier", .1, 6500, 97, " Hz"), feedback(.34), p("Output", -18, 18, 0, " dB")),
        VST_AW_PUREST("Airwindows PurestDrive", p("Intensity", 0, 1, .82, "")),
        VST_AW_FRACTURE("Airwindows Fracture", p("Density", 0, 1, .42, ""), p("Fracture", 0, 1, .46, ""), p("Output", -18, 12, -1.8, " dB")),
        VST_AW_MOJO("Airwindows Mojo", p("Input", -12, 12, 4.2, " dB")),
        PURE_DATA("Pure Data effect");

        final String label;
        final Param[] params;
        Fx(String label, Param... params) { this.label = label; this.params = params; }
        public Param[] params() { return params; }
        boolean hardware() { return name().startsWith("HW_"); }
        public String toString() { return label; }
    }

    static Param cutoff(double value) { return log("Frequency", 20, 20000, value, " Hz"); }
    static Param q() { return log("Q", .25, 18, .707, ""); }
    static Param time(double value) { return log("Time", 10, 1800, value, " ms"); }
    static Param rate(double value) { return log("Rate", .05, 28, value, " Hz"); }
    static Param feedback(double value) { return p("Feedback", -.94, .94, value, ""); }
    static Param gain(double value) { return log("Drive", 1, 35, value, "×"); }
    static Param threshold(double value) { return p("Threshold", -72, 0, value, " dB"); }

    static final class Effect {
        Fx type;
        double[] params;
        double mix;

        Effect(Fx type) { setType(type); }

        void setType(Fx type) {
            this.type = type;
            params = new double[type.params.length];
            for (int i = 0; i < params.length; i++) params[i] = type.params[i].initial;
            switch (type) {
                case DELAY: case PING_PONG: case MULTITAP: case ROOM: case HALL: case PLATE: case SPRING:
                    mix = .33; break;
                case CHORUS: case FLANGER: case PHASER: case COMB: case RESONATOR: case GRANULAR:
                case SMEAR: case FREEZE: case REVERSE_REVERB: case EXCITER: case DIFFUSER:
                case HW_SPACE_ECHO: case HW_BINSON: case HW_BBD: case HW_RACK_HALL: case HW_GATE_ROOM:
                case HW_EP3: case HW_MEMORYMAN: case HW_H910: case HW_H949: case HW_EMT140: case HW_EMT250:
                case HW_224: case HW_RMX16:
                case HW_PEDAL_DM2: case HW_PEDAL_DD3: case HW_PEDAL_RV2:
                    mix = .5; break;
                case HW_JUNO_CHORUS: case HW_DIMENSION: case HW_ENSEMBLE: case HW_PHASE90: case HW_ELECTRIC_FLANGE: case HW_CE1:
                case HW_PEDAL_UNIVIBE: case HW_PEDAL_SMALLSTONE: case HW_PEDAL_SMALLCLONE: case HW_PEDAL_MISTRESS: case HW_PEDAL_FREEZE:
                    mix = .54; break;
                default: mix = 1;
            }
        }

    }
}
