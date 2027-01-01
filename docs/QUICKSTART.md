# ArtemisWSPR quick start

For a SunSDR2 DX, a Hermes-Lite 2, or an ANAN-G2, G2-1K, 7000DLE or 8000DLE. **Start with receive.** The Hermes-Lite 2
has had limited testing on a real radio, with good results on receive and transmit. The ANAN-G2 is working well in
early testing on a real radio. The G2-1K, 7000DLE and 8000DLE have been tested only against a simulated radio.

Point the mouse at almost anything in the program to see what it does. Press **F1** to open this guide.

## 1. Before you start

- Unzip the whole folder somewhere you can write to, such as Documents. There is nothing to install.
- Check that the PC clock is right to within about a second. In Windows: **Settings > Time & language > Date & time >
  Sync now**. If it drifts, a free time program can keep it right. Use only one:
  [Dimension 4](http://www.thinkman.com/dimension4/),
  [Meinberg NTP](https://www.meinbergglobal.com/english/sw/ntp.htm) or
  [BktTimeSync](https://www.maniaradio.it/en/bkttimesync.html).
- Close any other program that is using the radio.
- Run **artemis-wspr-gui.exe**. Windows may say "Windows protected your PC", because the program isn't signed. Choose
  **More info > Run anyway** if you trust where it came from. If Windows asks about network access, allow it.

## 2. Connect

1. Type your call sign and grid square at the top. Red text means it can't be used as it stands.
2. Open **Settings** and choose your radio.
   - **SunSDR2 DX:** type its IP address in **Host/IP**. It needs firmware around 88; 99.27 doesn't work.
   - **Hermes-Lite 2:** press **Find radio**. If nothing is found, type its IP address.
   - **ANAN:** choose your model and type its IP address, as Thetis or your router shows it. Close Thetis first.
3. Press **OK**, choose a band, and press **Connect**. 40m and 20m are usually the busiest.

The first connection can take up to a minute. The cycle clock is grey until the radio is connected.

## 3. Receive

WSPR runs in two-minute cycles that start on even minutes. The first part-finished cycle is skipped, so allow up to four
minutes. Stations then appear in the table and as green tags on the waterfall.

- **DT**, at the top right, shows how far your clock is from the stations you hear. Under 1 second is good.
- The **green bar** above the waterfall is the receive passband. Drag its edges to change it, or double-click it to go
  back to normal.
- **Hop** changes band every cycle. Choose the bands in Settings.
- **Upload spots** sends what you hear to wsprnet.org under your call. It is off each time the program starts.

## 4. Transmit

**You need an amateur licence that covers the band and power.** The band limits built in are for Australia.

1. The first time, connect the radio to a **dummy load**, not an antenna.
2. Choose 1 W. Press **Enable TX**, read the message, and confirm.
3. Press **Tune**. It sends a steady tone for 10 seconds and shows the power. Press **Stop tune** part way through once, to
   see that the radio really stops.
4. Press **TX next cycle**. It transmits for 111 seconds from the next even minute. **STOP TX** ends it at any moment.
5. To go on by itself, turn transmit off, set **Auto TX** to about 20 %, and enable it again.

A Hermes-Lite 2 needs its low-pass filter board (N2ADR or similar) before it goes on an antenna. It also reports SWR, and
a transmission stops by itself if that stays above 3.

An ANAN transmits from its ANT1 socket. It reports SWR too, with the same stop. Its first power setting on each band is
kept low on purpose; let **Tune** run to the end a few times and calibration brings it up.

## 5. See who heard you

Press **WSPRnet spots**, or the arrow at the right edge. Your call is sent to wsprnet.org to search. Reports take a few
minutes to appear.

## 6. Set the frequency correction

Compare the frequency in the log after a transmission with the one other stations report.

- If they hear you **low**, divide the difference in Hz by the frequency in MHz, and enter it as a **minus** number in
  **Settings > Frequency correction**. For example, 23 Hz low on 14.097 MHz is -1.63.
- If they hear you **high**, enter a plus number.

Settings shows the result in Hz, so check that it matches the difference you started with.

## While it is minimized

A small window stays on top with the cycle, band and last few stations. The icon near the clock is green while receiving
and red while transmitting. Both can stop a transmission.

## If something goes wrong

| What you see | What to try |
|---|---|
| It doesn't connect | Check the radio's IP address and power, and close other radio programs. Let the program through Windows Firewall. |
| Waterfall works, but no stations | Check the PC clock, then try 40m at night or 20m by day. Allow a few cycles. |
| DT says "check clock" | Sync the PC clock. |
| **Enable TX** is grey | Point at it: the help says why. |
| Settings is grey | Turn transmit off first. |

To report a fault, choose **About > Report a bug**. For a hard one, first turn on **Settings > Logging > Keep a detailed
debug log**.

Free software under the GNU GPL v3. Source code and updates: https://github.com/Bubba-Zanetti/ArtemisWSPR
