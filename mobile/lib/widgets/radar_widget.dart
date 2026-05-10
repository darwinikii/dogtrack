import 'dart:math' as math;
import 'package:flutter/material.dart';
import 'package:latlong2/latlong.dart';
import 'package:provider/provider.dart';
import '../controllers/bluetooth_controller.dart';
import '../controllers/location_controller.dart';

class RadarWidget extends StatelessWidget {
  const RadarWidget({super.key});

  @override
  Widget build(BuildContext context) {
    final bt = context.watch<BluetoothController>();
    final loc = context.watch<LocationController>();

    if (loc.userPosition == null || bt.dogGps == null) {
      return Container();
    }

    final dogPos = LatLng(bt.dogGps!.lat, bt.dogGps!.lon);
    final distance = const Distance().as(
      LengthUnit.Meter,
      loc.userPosition!,
      dogPos,
    );

    final bearing = const Distance().bearing(loc.userPosition!, dogPos);

    final userHeading = loc.heading ?? 0;
    final relativeAngle = (bearing - userHeading) % 360;

    return Container(
      width: 110,
      height: 140,
      padding: const EdgeInsets.all(10),
      decoration: BoxDecoration(
        color: Colors.white.withValues(alpha: 0.85),
        borderRadius: BorderRadius.circular(20),
        boxShadow: [
          BoxShadow(
            color: Colors.black.withValues(alpha: 0.1),
            blurRadius: 32,
            offset: const Offset(0, 8),
          ),
        ],
      ),
      child: Column(
        children: [
          Expanded(
            child: Stack(
              alignment: Alignment.center,
              children: [
                Container(
                  decoration: BoxDecoration(
                    shape: BoxShape.circle,
                    border: Border.all(
                      color: Colors.blue.withValues(alpha: 0.2),
                      width: 2,
                    ),
                    gradient: RadialGradient(
                      colors: [
                        Colors.blue.withValues(alpha: 0.05),
                        Colors.transparent,
                      ],
                      stops: const [0.0, 0.7],
                    ),
                  ),
                ),
                Positioned(
                  top: 0,
                  bottom: 45,
                  child: Container(width: 2, color: Colors.blue),
                ),
                const Positioned(
                  top: 0,
                  child: Text(
                    "K",
                    style: TextStyle(
                      fontSize: 10,
                      color: Colors.blue,
                      fontWeight: FontWeight.bold,
                    ),
                  ),
                ),
                Transform.rotate(
                  angle: relativeAngle * math.pi / 180,
                  child: Stack(
                    alignment: Alignment.center,
                    children: [
                      Transform.translate(
                        offset: const Offset(0, -35),
                        child: const Text("🐕", style: TextStyle(fontSize: 20)),
                      ),
                    ],
                  ),
                ),
              ],
            ),
          ),
          const SizedBox(height: 8),
          Container(
            padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 3),
            decoration: BoxDecoration(
              color: Colors.blue,
              borderRadius: BorderRadius.circular(12),
            ),
            child: Text(
              distance > 1000
                  ? "${(distance / 1000).toStringAsFixed(2)} km"
                  : "${distance.round()} m",
              style: const TextStyle(
                color: Colors.white,
                fontSize: 12,
                fontWeight: FontWeight.bold,
              ),
            ),
          ),
        ],
      ),
    );
  }
}
