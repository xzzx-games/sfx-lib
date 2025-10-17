This is a sound effects library with a GUI for experimentation. I used LLM CLIs for almost everything, including the readme below. Have fun.

# SFX Library

A powerful C++ sound effects library with a domain-specific language (DSL) for creating complex audio synthesis and real-time parameter control.

## Features

### ✨ Core Capabilities
- **Text-based Sound Design**: Create complex audio using a simple DSL
- **Real-time Audio Generation**: PortAudio integration for live audio output
- **Modulator Chaining**: LFOs and ADSRs can modulate other modulators for complex effects
- **Dual-Mode GUI**: Real-time parameter tweaking OR DSL text editing
- **Multiple Voice Support**: Create layered compositions with independent voices
- **Built-in Effects**: Echo effects with configurable parameters

### 🎛️ Synthesis Components
- **Oscillators**: Square, Triangle, Sawtooth (Up/Down), Noise with configurable LFSR, Wavetable
- **Modulators**: LFOs with multiple wave types, ADSR envelopes
- **Effects**: Configurable echo with multiple repetitions, Resonant low-pass filter
- **Parameter Control**: Real-time modification of all synthesis parameters

### 🔗 Advanced Modulation
- **Chaining Support**: `v1.lfo1.lfo2` - LFO2 modulates LFO1's rate
- **Flexible Targets**: Modulate frequency, amplitude, duty cycle, echo parameters
- **Nested Modulation**: Create complex, evolving soundscapes

## Quick Start

### Building
```bash
make clean && make
```

### Running the GUI Application
```bash
./main.exe
```

The application opens with two modes:
1. **Real-time Mode**: Interactive sliders and controls for immediate audio feedback
2. **DSL Mode**: Text editor for programming complex sound sequences

## DSL Examples

### Simple Voice with LFO
```
# Create a triangle wave voice
0:add_voice,v1,W_TRIANGLE,440,0.3

# Add LFO to modulate frequency
100:add_lfo,v1,lfo1,W_SAW_ASC,2.0,50,true,false

# Start playing
500:note_on,v1,440

# End sequence
2000:done
```

### Advanced Chaining Example
```
# Voice with complex modulation chain
0:add_voice,v1,W_TRIANGLE,220,0.4

# Primary LFO for frequency modulation
100:add_lfo,v1,lfo1,W_SAW_ASC,2.0,50,true,false

# Secondary LFO to modulate the first LFO's rate (chaining!)
200:add_lfo,v1.lfo1,lfo2,W_TRIANGLE,0.5,1.0,true,false
300:mod_target,v1.lfo1,lfo2,MOD_RATE

# ADSR envelope for amplitude
400:add_adsr,v1,env1,0.2,0.3,0.7,1.0
500:mod_target,v1,env1,MOD_AMP

# Start note and add echo
600:note_on,v1,440
800:add_echo,v1,0.5,0.2,3,0.6,false

3000:done
```

### Multi-Voice Composition
```
# Bass voice
0:add_voice,bass,W_SAW_ASC,110,0.4
100:add_lfo,bass,bass_lfo,W_TRIANGLE,0.3,20,true,false
200:mod_target,bass,bass_lfo,MOD_FREQ

# Lead voice with complex modulation
500:add_voice,lead,W_TRIANGLE,440,0.3
600:add_lfo,lead,lead_lfo,W_SAW_ASC,4.0,80,true,false
700:add_lfo,lead.lead_lfo,rate_mod,W_TRIANGLE,0.8,2.0,true,false
800:mod_target,lead.lead_lfo,rate_mod,MOD_RATE

# Start both voices
1000:note_on,bass,110
1100:note_on,lead,440

4000:done
```

### Noise-Based Sound Effects
```
# Hi-hat (crisp white noise burst)
0:add_voice,hihat,W_NOISE,4000,0.4
0:set_noise_params,hihat,12345,0xB400,16
10:add_adsr,hihat,env,0.001,0.05,0.0,0.05,1.0
10:mod_target,hihat,env,MOD_AMP
100:note_on,hihat,4000
300:note_off,hihat

# Snare drum (pitched noise + decay)
500:add_voice,snare,W_NOISE,250,0.6
500:set_noise_params,snare,54321,0x48,8
510:add_lfo,snare,pitch,W_SAW_DESC,0.0,180,false,false
520:mod_target,snare,pitch,MOD_FREQ
530:add_adsr,snare,senv,0.001,0.15,0.0,0.1,1.0
540:mod_target,snare,senv,MOD_AMP
600:note_on,snare,250
800:note_off,snare

# Laser zap (descending pitch sweep)
1000:add_voice,laser,W_NOISE,3000,0.5
1000:set_noise_params,laser,9999,0x48,6
1010:add_lfo,laser,sweep,W_SAW_DESC,0.0,2500,false,false
1020:mod_target,laser,sweep,MOD_FREQ
1030:add_adsr,laser,lenv,0.001,0.2,0.0,0.05,1.0
1040:mod_target,laser,lenv,MOD_AMP
1100:note_on,laser,3000
1350:note_off,laser

1500:done
```

### Filtered Bass with Sweep
```
# Filtered sawtooth bass with LFO filter sweep
0:add_voice,bass,W_SAW_ASC,110,0.5
0:add_filter,bass,400,0.7
10:add_lfo,bass,sweep,W_SAW_ASC,0.5,3000,false,false
20:mod_target,bass,sweep,MOD_FILTER_CUTOFF
30:add_adsr,bass,env,0.3,0.2,0.6,0.5,1.0
40:mod_target,bass,env,MOD_AMP
100:note_on,bass,110
2000:note_off,bass
3000:done
```

## Command Reference

### Voice Commands
- `add_voice,id,wave_type,freq,amp` - Create new voice
- `note_on,id,freq` - Start playing note
- `note_off,id` - Stop playing note
- `remove_voice,id` - Delete voice

### Modulator Commands (with Chaining)
- `add_lfo,target,id,wave,rate,depth,bipolar,sample_hold` - Add LFO
- `add_adsr,target,id,attack,decay,sustain,release[,amount]` - Add ADSR (optional amount controls modulation depth)
- `mod_target,target,mod_id,target_type` - Set modulation target
- `remove_mod,target,mod_id` - Remove modulator

**Chaining Syntax**: Use dot notation for nested targets
- `v1` - targets voice directly
- `v1.lfo1` - targets LFO within voice
- `v1.lfo1.lfo2` - targets LFO2 within LFO1

### Effect Commands
- `add_echo,voice_id,size,delay,reps,decay,cutoff` - Add echo effect
- `remove_echo,voice_id` - Remove echo
- `add_filter,voice_id,cutoff,resonance` - Add low-pass filter
- `remove_filter,voice_id` - Remove filter

### Control Commands
- `done` - End sequence
- `set_sample_rate,rate` - Change sample rate
- `set_global_volume,level` - Set master volume
- `set_voice_param,id,param,value` - Modify voice parameter

## Wave Types
- `W_SQUARE` - Square wave
- `W_TRIANGLE` - Triangle wave
- `W_SAW_ASC` - Ascending sawtooth
- `W_SAW_DESC` - Descending sawtooth
- `W_NOISE` - Noise (configurable LFSR-based pseudo-random generator)
- `W_WAVETABLE` - Wavetable (requires samples)

### Noise Oscillator

The noise oscillator uses a Linear Feedback Shift Register (LFSR) to generate pseudo-random sequences. Unlike analog white noise, LFSR noise is deterministic and repeatable, making it perfect for retro/chiptune sound effects.

**Parameters**:
- **Seed**: Initial LFSR state (1 to 2^width-1). Different seeds produce different noise patterns.
- **Taps**: Feedback polynomial bitmask. Controls which bits feed back into the register.
- **Width**: LFSR register width in bits (2-31). Larger widths create longer repeating cycles.

**Setting Noise Parameters**:
```
# After creating a W_NOISE voice, configure its LFSR
0:add_voice,snare,W_NOISE,800,0.5
0:set_noise_params,snare,12345,0xB400,16
```

**What Sounds Can You Make?**

Different parameter combinations create distinct sonic characteristics:

1. **Classic White Noise** (General purpose, hi-hats, cymbals):
   - Width: 16-24 bits
   - Frequency: 2000-10000 Hz
   - Taps: 0xB400 (16-bit), 0xE10000 (24-bit)
   - Example: Crisp hi-hat, snare rattle, cymbal shimmer

2. **Crunchy/Bitcrushed Noise** (8-bit game sounds):
   - Width: 4-8 bits
   - Frequency: 500-2000 Hz
   - Taps: 0x48 (8-bit)
   - Example: NES/Game Boy style percussion, explosions

3. **Pitched/Tonal Noise** (Snare drums, toms):
   - Width: 8-12 bits
   - Frequency: 100-400 Hz
   - Add frequency sweep with LFO
   - Example: Pitched snare drum with decay

4. **Wind/Breath Effects**:
   - Width: 20-31 bits (longer patterns)
   - Frequency: 200-800 Hz
   - Low amplitude (0.1-0.3)
   - Add slow LFO for variation
   - Example: Wind, breath, whoosh sounds

5. **Laser/Zap Effects**:
   - Width: 4-8 bits
   - Frequency: 2000-4000 Hz
   - Fast frequency sweep (descending LFO)
   - Example: Retro laser shots, sci-fi sounds

**Common Tap Values**:
- 4-bit: 0x9 (extreme lo-fi)
- 6-bit: 0x3 (NES short mode - metallic percussion)
- 8-bit: 0x48, 0xB8
- 15-bit: 0x3 (NES long mode - classic hiss/white noise, use seed ≥ 0x4000)
- 16-bit: 0xB400, 0xD008
- 24-bit: 0xE10000
- 31-bit: 0x48000000 (maximum length sequence)

**NES/Famitracker Settings**:
For authentic NES sounds, use these exact configurations:
- **Short Mode** (metallic, percussion): Width=6, Taps=3, Seed=1 or higher
- **Long Mode** (hiss, atmosphere): Width=15, Taps=3, Seed=16384 (0x4000) or higher
- Common NES frequencies: 440Hz, 880Hz, 1760Hz, 3520Hz
- Note: Avoid seed=1 for 15-bit mode; use 0x4000 or higher for best results

## Modulation Targets
- `MOD_FREQ` - Frequency modulation
- `MOD_AMP` - Amplitude modulation
- `MOD_DUTY` - Duty cycle (square waves)
- `MOD_RATE` - Rate modulation (for LFOs)
- `MOD_DEPTH` - Depth modulation (for LFOs)
- `MOD_ECHO_DELAY` - Echo delay modulation
- `MOD_ECHO_DECAY` - Echo decay modulation
- `MOD_FILTER_CUTOFF` - Filter cutoff frequency modulation
- `MOD_FILTER_RES` - Filter resonance modulation

## Real-time Mode

The GUI provides interactive controls for:
- **Voice Parameters**: Frequency, amplitude, wave type, duty cycle
- **LFO Controls**: Rate, depth, wave type, bipolar/unipolar, targets
- **ADSR Controls**: Attack, decay, sustain, release times and targets
- **Echo Controls**: Size, delay, repetitions, decay, cutoff mode
- **Filter Controls**: Cutoff frequency, resonance
- **Global Controls**: Master volume, audio on/off

All parameters update in real-time with immediate audio feedback.

## Programming Interface

### Creating SFX Instances
```cpp
#include "sfx_instance.hpp"

// From text
std::string dsl = "0:add_voice,v1,W_TRIANGLE,440,0.3\n500:note_on,v1,440\n2000:done";
SfxInstance sfx(dsl);

// Generate samples
auto samples = sfx.getSamples(44100); // 1 second at 44.1kHz

// Check if done
if (sfx.isDone()) {
    std::cout << "Sequence finished" << std::endl;
}

// Generate WAV file
sfx.toFile("output"); // Creates output.wav
```

### Embedding in Other Projects
- Add `src/` to your include path or build it into a static/dynamic library; the runtime does not rely on any global GUI state.
- Link against the same third-party dependencies used by the GUI (`PortAudio`, `GLFW3`, `OpenGL`, platform system libs).
- Reuse DSL scripts generated by the GUI by shipping the plain text and the `samples/` folder. Custom waveforms are now embedded via `define_sample` commands, so a standalone DSL file will recreate them automatically, while the companion `.wav` files in `samples/` remain available if another tool expects raw audio.
- When constructing `SfxInstance`, set `sampleBasePath` or resolve relative paths if your assets live outside the working directory.

### Real-time Processing
```cpp
// Process sample-by-sample for real-time audio
float sample = sfx.process(); // Returns next sample
```

## File Structure
```
src/
├── sfx_instance/          # Main DSL processor
├── voice/                 # Voice synthesis
├── oscillators/           # Wave generation
├── modulators/           # LFO and ADSR
├── effects/              # Audio effects
└── util/                 # Utilities

main.cpp                  # Dual-mode GUI application
DSL_REFERENCE.md          # Complete command reference
future.md                 # Development roadmap
```

## Dependencies
- **PortAudio**: Real-time audio I/O
- **GLFW3**: Window management
- **OpenGL**: Graphics rendering
- **ImGui**: GUI framework (included)

## Build Requirements
- C++17 compatible compiler
- Make
- MSYS2/MinGW (Windows) or equivalent on other platforms

## Examples
- `example_chain.txt` - Basic chaining demonstration
- `advanced_example.txt` - Complex multi-voice composition
- `noise_examples.txt` - Noise oscillator sound effects (hi-hats, snares, lasers, explosions)
- `test_sfx.cpp` - Programming interface examples

The SFX Library enables both real-time experimentation and programmatic sound design through its dual-mode interface and powerful modulation chaining system.

## Sampling

Use this ffmpeg command to downsample:

ffmpeg -i input.wav -ar 8000 -ac 1 -acodec pcm_u8 output.wav
