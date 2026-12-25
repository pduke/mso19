# GTK4 application
First native desktop front end in 0.2.0. Build with make gui and run ./mso19.
The acquisition worker opens the serial device once and publishes complete
waveforms to the GTK main thread. DC, auto triggering and nominal 1 MS/s are
fixed for now. The voltage display uses the factory calibration and center
512, with selectable 1x/10x attenuation. Select matching physical probe mode.
Use Run, Stop and Save CSV; saved captures go to the current directory.
Graphical layout and GTK4 build require validation on a Linux machine with
GTK4 development headers; the library, serial simulation and waveform
calculation tests are separate.

0.2.1 adds a voltage-level spin control and rising/falling edge selection
using the hardware trigger. Stop before changing trigger or probe settings,
then Run. With a 10x probe on a 3.3 V square wave, try 1.60 V rising edge.

0.2.2 corrects the default timebase to 500 kS/s on this MSO-19.2 and
adds provisional 250 kS/s and 1 MS/s settings. Stop before changing.
Existing captured frames retain the rate at acquisition; CSV includes
the corresponding nominal time in microseconds.

0.2.3: Time/div (or Full record), auto/manual sample rate and horizontal
position. Time/div and pan can change live or stopped. Stop/Run to apply
a new automatically selected physical sample rate. Wider views do not
invent data. Trigger position is unchanged. All CSV rows are retained.

0.2.5: automatic and manual rate changes apply live, at acquisition
boundaries. Each frame stores its acquisition rate; previous frames are
not retimed. Probe and trigger controls still require Stop/Run.


0.2.6: V/div is in actual probe-tip volts, independent of probe selection.
View center (V) and Zero adjust the display only, live or stopped.
ADC range is distinct from display range; ADC CLIP indicates samples
at either ADC rail. Calibration and attenuation are retained for each
record. No hardware DAC offset changes are introduced.

0.2.7: trigger level and edge apply live between completed frames, like
sample rate. Probe changes still require Stop/Run. All current adjustable
controls and normal/maximized window size are automatically saved to
~/.config/mso19/settings.conf (or the XDG config directory). Device
selection uses the USB serial rather than the ttyUSB number. The next
launch starts stopped. Settings storage and serial updates are tested
independently of GTK.

0.2.8: Stabilize uses a hysteresis-qualified crossing of the selected
voltage and edge from each captured frame, aligning both analog and digital
traces to it. Status distinguishes hardware reported normal/forced trigger
from verified data edges. If the opposite edge is closer to the nominal
hardware trigger position, status says so. Disable Stabilize to inspect
raw positioning; CSV is always unchanged. No wrapping or invented data.

0.2.9: Stabilize+Auto selects a record about twice the display time when
the available clocks allow it, and reserves pan margin at either end.
This avoids blinking blank ends caused by shifting a nearly full-record
view. Manual sample rate and Full record are still honored. A limited
margin/partial record is explicitly indicated rather than inventing data.
