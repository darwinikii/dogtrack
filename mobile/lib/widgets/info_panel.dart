import 'package:flutter/material.dart';
import 'package:provider/provider.dart';
import '../controllers/bluetooth_controller.dart';
import '../controllers/location_controller.dart';
import 'package:latlong2/latlong.dart';

class InfoPanel extends StatelessWidget {
  const InfoPanel({super.key});

  @override
  Widget build(BuildContext context) {
    final bt = context.watch<BluetoothController>();
    final loc = context.watch<LocationController>();

    int? distance;
    if (loc.userPosition != null && bt.dogGps != null) {
      distance = const Distance()
          .as(
            LengthUnit.Meter,
            loc.userPosition!,
            LatLng(bt.dogGps!.lat, bt.dogGps!.lon),
          )
          .toInt();
    }

    return Container(
      padding: const EdgeInsets.all(20),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Center(
            child: Container(
              width: 40,
              height: 5,
              decoration: BoxDecoration(
                color: Colors.grey[300],
                borderRadius: BorderRadius.circular(3),
              ),
            ),
          ),
          const SizedBox(height: 20),
          Row(
            mainAxisAlignment: MainAxisAlignment.spaceBetween,
            children: [
              const Text(
                "Köpek Detayları",
                style: TextStyle(fontSize: 20, fontWeight: FontWeight.bold),
              ),
              Container(
                padding: const EdgeInsets.symmetric(
                  horizontal: 12,
                  vertical: 6,
                ),
                decoration: BoxDecoration(
                  color: Colors.blue.withValues(alpha: 0.1),
                  borderRadius: BorderRadius.circular(20),
                ),
                child: Row(
                  mainAxisSize: MainAxisSize.min,
                  children: [
                    _StatusItem(
                      icon: Icons.battery_charging_full_rounded,
                      value: bt.powerStatus != null
                          ? "%${bt.powerStatus!.batteryPercentage.round()}"
                          : "%--",
                      color: Colors.green,
                    ),
                    const SizedBox(width: 12),
                    _StatusItem(
                      icon: Icons.satellite_alt_rounded,
                      value: bt.dogGps?.sats.toString() ?? "--",
                      color: Colors.blue,
                    ),
                    const SizedBox(width: 12),
                    _StatusItem(
                      icon: Icons.timer_outlined,
                      value: bt.lastRtt != null ? "${bt.lastRtt}ms" : "--ms",
                      color: Colors.orange,
                    ),
                  ],
                ),
              ),
            ],
          ),
          const SizedBox(height: 20),
          Expanded(
            child: GridView.count(
              crossAxisCount: 2,
              crossAxisSpacing: 15,
              mainAxisSpacing: 15,
              childAspectRatio: 2.5,
              children: [
                _DataCard(
                  label: "Hız",
                  value: bt.dogGps != null
                      ? "${bt.dogGps!.speed.toStringAsFixed(1)} km/s"
                      : "-- km/s",
                ),
                _DataCard(
                  label: "Mesafe",
                  value: distance != null
                      ? (distance > 1000
                            ? "${(distance / 1000).toStringAsFixed(2)} km"
                            : "$distance m")
                      : "-- m",
                ),
                _DataCard(label: "Durum", value: bt.motionState ?? "--"),
                _DataCard(
                  label: "GPS Kalitesi",
                  value: _getGpsQuality(
                    bt.dogGps?.sats ?? 0,
                    bt.dogGps?.hdop ?? 99,
                  ),
                ),
                _DataCard(
                  label: "LoRa RSSI",
                  value: bt.rfStatus != null
                      ? "${bt.rfStatus!.rssi} dBm"
                      : "-- dBm",
                ),
                _DataCard(
                  label: "LoRa SNR",
                  value: bt.rfStatus != null
                      ? "${bt.rfStatus!.snr} dB"
                      : "-- dB",
                ),
                _DataCard(
                  label: "Voltaj",
                  value: bt.powerStatus != null
                      ? "${(bt.powerStatus!.vbat / 1000).toStringAsFixed(2)} V"
                      : "-- V",
                ),
                _DataCard(
                  label: "Köpek Yönü",
                  value: bt.dogGps != null ? "${bt.dogGps!.heading}°" : "--°",
                ),
                _DataCard(
                  label: "Yükseklik",
                  value: bt.dogGps != null
                      ? "${bt.dogGps!.alt.toStringAsFixed(1)} m"
                      : "-- m",
                ),
                _DataCard(
                  label: "Çalışma Süresi",
                  value: bt.sysStatus != null
                      ? "${bt.sysStatus!.uptime} s"
                      : "-- s",
                ),
              ],
            ),
          ),
          ElevatedButton(
            onPressed: bt.isConnected ? () => bt.sendPing() : null,
            style: ElevatedButton.styleFrom(
              backgroundColor: Colors.blue,
              minimumSize: const Size(double.infinity, 50),
              shape: RoundedRectangleBorder(
                borderRadius: BorderRadius.circular(12),
              ),
            ),
            child: const Text(
              "Ping",
              style: TextStyle(
                color: Colors.white,
                fontWeight: FontWeight.bold,
              ),
            ),
          ),
        ],
      ),
    );
  }
}

class _DataCard extends StatelessWidget {
  final String label;
  final String value;

  const _DataCard({required this.label, required this.value});

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.all(10),
      decoration: BoxDecoration(
        color: Colors.grey[100],
        borderRadius: BorderRadius.circular(10),
        border: Border.all(color: Colors.grey[200]!),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        mainAxisAlignment: MainAxisAlignment.center,
        children: [
          Text(
            label.toUpperCase(),
            style: const TextStyle(fontSize: 10, color: Colors.grey),
          ),
          const SizedBox(height: 2),
          Text(
            value,
            style: const TextStyle(
              fontSize: 16,
              fontWeight: FontWeight.bold,
              color: Colors.black,
            ),
          ),
        ],
      ),
    );
  }
}

class _StatusItem extends StatelessWidget {
  final IconData icon;
  final String value;
  final Color color;

  const _StatusItem({
    required this.icon,
    required this.value,
    required this.color,
  });

  @override
  Widget build(BuildContext context) {
    return Row(
      mainAxisSize: MainAxisSize.min,
      children: [
        Icon(icon, size: 16, color: color),
        const SizedBox(width: 4),
        Text(
          value,
          style: TextStyle(
            fontSize: 12,
            fontWeight: FontWeight.bold,
            color: Colors.blue[900],
          ),
        ),
      ],
    );
  }
}

String _getGpsQuality(int sats, int hdop) {
  if (sats >= 10 && hdop <= 2) return "Mükemmel";
  if (sats >= 6 && hdop <= 5) return "İyi";
  if (sats >= 4) return "Orta";
  if (sats > 0) return "Zayıf";
  return "Fix Yok";
}
