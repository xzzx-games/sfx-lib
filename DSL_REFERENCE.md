# SFX DSL Command Reference

This document describes the Domain Specific Language (DSL) for creating sound effects using the SFX Library.

## Command Syntax

Commands follow this format:
```
timestamp:command_name,arg1,arg2,arg3,...
```

- **timestamp**: Time in milliseconds when the command should execute
- **command_name**: The name of the command
- **arguments**: Comma-separated parameters for the command

## Comments

Lines starting with `#` or `//` are treated as comments and ignored.

## Voice Commands

### add_voice
Creates a new voice with specified parameters.

**Syntax**: `timestamp:add_voice,voice_id[,wave_type,frequency,amplitude]`

**Parameters**:
- `voice_id` (required): Unique identifier for the voice
- `wave_type` (optional, default: W_TRIANGLE): Wave type (see Wave Types section)
- `frequency` (optional, default: 220): Base frequency in Hz
- `amplitude` (optional, default: 0.3): Base amplitude (0.0-1.0)

**Example**:
```
0:add_voice,v1,W_SQUARE,440,0.5
```

### note_on
Triggers a note on the specified voice.

**Syntax**: `timestamp:note_on,voice_id,frequency`

**Parameters**:
- `voice_id`: Voice identifier
- `frequency`: Note frequency in Hz

**Example**:
```
1000:note_on,v1,440
```

### note_off
Triggers a note off on the specified voice.

**Syntax**: `timestamp:note_off,voice_id`

**Parameters**:
- `voice_id`: Voice identifier

**Example**:
```
3000:note_off,v1
```

### remove_voice
Removes a voice completely.

**Syntax**: `timestamp:remove_voice,voice_id`

**Parameters**:
- `voice_id`: Voice identifier

### set_voice_sample
Associates a wavetable or sample file with a voice. This is used for both recorded samples and custom waveforms exported from the GUI.

**Syntax**: `timestamp:set_voice_sample,voice_id,path[,root_freq,loop_start,loop_end]`

**Parameters**:
- `voice_id`: Voice identifier
- `path`: File path or embedded sample reference. Use normal relative or absolute paths for `.wav` files. To reference embedded data defined with `define_sample`, prefix the identifier with `@` (for example `@v1_custom`).
- `root_freq` (optional): Base pitch for playback (defaults to the voice frequency).
- `loop_start`, `loop_end` (optional): Sample indices for looping; omit to use the full sample.

**Notes**:
- GUI exports will also emit comments like `# sample_file v1=samples/v1_custom_wave.wav` to help you bundle the corresponding assets when sharing a project.
- When using `@sample_id`, the data must be defined earlier in the script via `define_sample`.

### set_noise_params
Configures the linear-feedback shift register (LFSR) that powers the noise oscillator.

**Syntax**: `timestamp:set_noise_params,voice_id,seed,taps,width`

**Parameters**:
- `voice_id`: Voice identifier (must already exist via `add_voice`).
- `seed`: Initial LFSR state; values are clamped to the selected width and forced non-zero.
- `taps`: Tap bitmask that defines the feedback polynomial; also masked to the given width.
- `width`: LFSR width in bits (2-31). Larger widths create longer pseudo-random cycles.

**Notes**:
- GUI exports mask `seed` and `taps` to the active width automatically.
- Emit the command immediately after `add_voice` for deterministic results.
- Adjusting noise parameters has no effect on non-noise wave types, but the command is ignored gracefully.

### define_sample
Embeds raw sample data directly inside the DSL script. Embedded samples remove the need for separate `.wav` files when sharing patches.

**Syntax**: `timestamp:define_sample,sample_id,sample_rate,s0|s1|...|sN`

**Parameters**:
- `sample_id`: Identifier referenced later by `set_voice_sample` (use `@sample_id` there).
- `sample_rate`: Playback sample rate for the embedded data.
- `s0|s1|...|sN`: Pipe-separated list of floating-point samples in the range -1 to 1.

**Example**:
```
0:define_sample,v1_custom,44100,0|0.25|0.5|0.25|0|...
0:add_voice,v1,W_CUSTOM,440,0.3
0:set_voice_sample,v1,@v1_custom,440,0,5
```

Embedded data is parsed before any `set_voice_sample` commands at the same timestamp, so placing the definition immediately above the usage (as the GUI exporter does) is sufficient.

## Modulator Commands (with Chaining Support)

### add_lfo
Adds an LFO (Low Frequency Oscillator) to a voice or another modulator.

**Syntax**: `timestamp:add_lfo,target,lfo_id[,wave_type,rate,depth,bipolar,sample_hold,sh_rate]`

**Parameters**:
- `target`: Target voice or modulator path (e.g., "v1" or "v1.lfo1" for chaining)
- `lfo_id`: Unique identifier for this LFO
- `wave_type` (optional, default: W_TRIANGLE): LFO wave type
- `rate` (optional, default: 1.0): LFO rate in Hz
- `depth` (optional, default: 1.0): Modulation depth
- `bipolar` (optional, default: true): true for -1 to +1, false for 0 to 1
- `sample_hold` (optional, default: false): Enable sample and hold mode
- `sh_rate` (optional, default: 0.10): Sample and hold rate in seconds

**Examples**:
```
# Add LFO to voice frequency
100:add_lfo,v1,lfo1,W_SAW_ASC,2.0,50,true,false

# Chain LFO to modulate another LFO's rate
200:add_lfo,v1.lfo1,lfo2,W_TRIANGLE,0.5,1.0,true,false
```

### add_adsr
Adds an ADSR envelope to a voice or another modulator.

**Syntax**: `timestamp:add_adsr,target,adsr_id[,attack,decay,sustain,release,amount]`

**Parameters**:
- `target`: Target voice or modulator path
- `adsr_id`: Unique identifier for this ADSR
- `attack` (optional, default: 0.1): Attack time in seconds
- `decay` (optional, default: 0.1): Decay time in seconds
- `sustain` (optional, default: 0.7): Sustain level (0.0-1.0)
- `release` (optional, default: 0.3): Release time in seconds
- `amount` (optional, default: 1.0): Peak modulation amount. For voice frequency targets this is in Hz; for amplitude targets it scales 0-1.

**Example**:
```
400:add_adsr,v1,env1,0.2,0.3,0.7,1.0
```

### mod_target
Sets the modulation target for a modulator.

**Syntax**: `timestamp:mod_target,target,mod_id,target_type`

**Parameters**:
- `target`: Target voice or modulator path
- `mod_id`: Modulator identifier
- `target_type`: What to modulate (see Modulation Targets section)

**Example**:
```
500:mod_target,v1,env1,MOD_AMP
300:mod_target,v1.lfo1,lfo2,MOD_RATE
```

### remove_mod
Removes a modulator from a voice or another modulator.

**Syntax**: `timestamp:remove_mod,target,mod_id`

**Parameters**:
- `target`: Target voice or modulator path
- `mod_id`: Modulator identifier

## Effect Commands

### add_echo
Adds an echo effect to a voice.

**Syntax**: `timestamp:add_echo,voice_id[,size,delay,repetitions,decay,cutoff_source]`

**Parameters**:
- `voice_id`: Voice identifier
- `size` (optional, default: 1.0): Buffer size in seconds
- `delay` (optional, default: 0.5): Delay time in seconds
- `repetitions` (optional, default: 3): Number of echo repetitions
- `decay` (optional, default: 0.5): Decay factor per repetition
- `cutoff_source` (optional, default: false): Cut off original signal

**Example**:
```
800:add_echo,v1,0.5,0.2,3,0.6,false
```

### remove_echo
Removes echo effect from a voice.

**Syntax**: `timestamp:remove_echo,voice_id`

**Example**:
```
2000:remove_echo,v1
```

### add_filter
Adds a low-pass filter to a voice for tone shaping.

**Syntax**: `timestamp:add_filter,voice_id[,cutoff,resonance]`

**Parameters**:
- `voice_id` (required): Voice identifier
- `cutoff` (optional, default: 20000): Cutoff frequency in Hz (20-20000)
- `resonance` (optional, default: 0.0): Resonance amount (0.0-0.99)

**Example**:
```
0:add_filter,v1,800,0.7
```

**Notes**:
- Higher cutoff = brighter sound
- Resonance adds emphasis at the cutoff frequency
- Can be modulated with LFOs for filter sweeps

### remove_filter
Removes filter from a voice.

**Syntax**: `timestamp:remove_filter,voice_id`

**Example**:
```
2000:remove_filter,v1
```

## Playback Control Commands

### done
Marks the end of the sequence. No more samples will be generated after this command.

**Syntax**: `timestamp:done`

**Example**:
```
5000:done
```

### set_sample_rate
Changes the sample rate for the entire instance.

**Syntax**: `timestamp:set_sample_rate,rate`

**Parameters**:
- `rate`: Sample rate in Hz

**Example**:
```
0:set_sample_rate,48000
```

### set_global_volume
Sets the global volume multiplier.

**Syntax**: `timestamp:set_global_volume,level`

**Parameters**:
- `level`: Volume level (0.0-1.0+)

**Example**:
```
0:set_global_volume,0.8
```

## Parameter Modification Commands

### set_voice_param
Modifies voice parameters in real-time.

**Syntax**: `timestamp:set_voice_param,voice_id,parameter,value`

**Parameters**:
- `voice_id`: Voice identifier
- `parameter`: Parameter name (frequency/freq, amplitude/amp, duty)
- `value`: New value

**Example**:
```
2000:set_voice_param,v1,frequency,880
```

## Wave Types

- `W_SQUARE`: Square wave
- `W_TRIANGLE`: Triangle wave
- `W_SAW_ASC`: Ascending sawtooth wave
- `W_SAW_DESC`: Descending sawtooth wave
- `W_NOISE`: Noise (pseudo-random LFSR; configure with `set_noise_params`)
- `W_WAVETABLE`: Wavetable (requires loaded sample)

## Modulation Targets

- `MOD_FREQ`: Modulate frequency
- `MOD_DUTY`: Modulate duty cycle (for square waves)
- `MOD_AMP`: Modulate amplitude
- `MOD_ECHO_DELAY`: Modulate echo delay
- `MOD_ECHO_DECAY`: Modulate echo decay
- `MOD_ECHO_MIX`: Modulate echo mix
- `MOD_DEPTH`: Modulate modulation depth (for LFOs)
- `MOD_RATE`: Modulate rate (for LFOs)
- `MOD_FILTER_CUTOFF`: Modulate filter cutoff frequency
- `MOD_FILTER_RES`: Modulate filter resonance

## Chaining Examples

### LFO Modulating Another LFO
```
# Create voice
0:add_voice,v1,W_TRIANGLE,220,0.5

# Add primary LFO to modulate frequency
100:add_lfo,v1,lfo1,W_SAW_ASC,2.0,50,true,false

# Add secondary LFO to modulate the first LFO's rate
200:add_lfo,v1.lfo1,lfo2,W_TRIANGLE,0.5,1.0,true,false
300:mod_target,v1.lfo1,lfo2,MOD_RATE

# Play note
600:note_on,v1,440
3000:done
```

### ADSR Modulating LFO Depth
```
# Create voice and LFO
0:add_voice,v1,W_SQUARE,440,0.3
100:add_lfo,v1,lfo1,W_TRIANGLE,4.0,100,true,false

# Add ADSR to control LFO depth
200:add_adsr,v1.lfo1,env1,0.1,0.2,0.8,0.5
300:mod_target,v1.lfo1,env1,MOD_DEPTH

# Trigger envelope and play
400:note_on,v1,440
2000:note_off,v1
3000:done
```

### Complex Multi-Layer Modulation
```
# Base voice
0:add_voice,v1,W_TRIANGLE,110,0.4

# Primary frequency modulation
100:add_lfo,v1,vibrato,W_TRIANGLE,5.0,10,true,false

# Slow rate modulation of vibrato
200:add_lfo,v1.vibrato,rate_mod,W_SAW_ASC,0.2,2.0,true,false
300:mod_target,v1.vibrato,rate_mod,MOD_RATE

# Amplitude envelope
400:add_adsr,v1,amp_env,0.3,0.4,0.6,1.0
500:mod_target,v1,amp_env,MOD_AMP

# Echo with decay modulation
600:add_echo,v1,1.0,0.3,4,0.7,false
700:add_lfo,v1,echo_mod,W_TRIANGLE,0.1,0.3,false,false

# Play sequence
800:note_on,v1,220
3000:note_off,v1
4000:done
```

This DSL provides powerful modulation chaining capabilities allowing for complex, evolving soundscapes and effects.
