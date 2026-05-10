import 'package:flutter/foundation.dart' show kIsWeb;
import 'package:flutter/material.dart';
import 'package:provider/provider.dart';
import '../controllers/bluetooth_controller.dart';
import '../controllers/location_controller.dart';

class BluetoothDeviceSelector extends StatefulWidget {
  const BluetoothDeviceSelector({super.key});

  @override
  State<BluetoothDeviceSelector> createState() =>
      _BluetoothDeviceSelectorState();
}

class _BluetoothDeviceSelectorState extends State<BluetoothDeviceSelector> {
  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addPostFrameCallback((_) async {
      final bt = context.read<BluetoothController>();
      await bt.startScan();
      
      if (kIsWeb && bt.scanResults.isNotEmpty) {
        final device = bt.scanResults.first.device;
        bt.connectToDevice(device);
        if (mounted) Navigator.pop(context);
      }
    });
  }

  @override
  Widget build(BuildContext context) {
    return Dialog(
      shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
      child: Container(
        padding: const EdgeInsets.all(16),
        width: double.maxFinite,
        constraints: const BoxConstraints(maxHeight: 400),
        child: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            Row(
              mainAxisAlignment: MainAxisAlignment.spaceBetween,
              children: [
                const Text(
                  "Cihaz Seçin",
                  style: TextStyle(fontSize: 18, fontWeight: FontWeight.bold),
                ),
                Consumer<BluetoothController>(
                  builder: (context, bt, _) {
                    return bt.isScanning
                        ? const SizedBox(
                            width: 20,
                            height: 20,
                            child: CircularProgressIndicator(strokeWidth: 2),
                          )
                        : IconButton(
                            icon: const Icon(Icons.refresh),
                            onPressed: () => bt.startScan(),
                          );
                  },
                ),
              ],
            ),
            const Divider(),
            Expanded(
              child: Consumer<BluetoothController>(
                builder: (context, bt, _) {
                  final seen = <String>{};
                  final uniqueResults = bt.scanResults.where((r) {
                    final name = r.device.platformName;
                    if (name.isEmpty) return false;
                    return seen.add(r.device.remoteId.toString());
                  }).toList();

                  return ListView.builder(
                    itemCount: uniqueResults.length + 1,
                    itemBuilder: (context, index) {
                      if (index == 0) {
                        return ListTile(
                          leading: const Icon(
                            Icons.bug_report,
                            color: Colors.orange,
                          ),
                          title: const Text("Test Cihazı (Simülasyon)"),
                          subtitle: const Text("Yazılımsal veri üretir"),
                          onTap: () {
                            final loc = context.read<LocationController>();
                            bt.stopScan();
                            bt.connectToMockDevice(startPos: loc.userPosition);
                            Navigator.pop(context);
                          },
                        );
                      }

                      final result = uniqueResults[index - 1];
                      final name = result.device.platformName;
                      return ListTile(
                        leading: const Icon(Icons.bluetooth),
                        title: Text(name),
                        subtitle: Text(result.device.remoteId.toString()),
                        trailing: Text("${result.rssi} dBm"),
                        onTap: () {
                          bt.stopScan();
                          bt.connectToDevice(result.device);
                          Navigator.pop(context);
                        },
                      );
                    },
                  );
                },
              ),
            ),
            const SizedBox(height: 8),
            TextButton(
              onPressed: () {
                context.read<BluetoothController>().stopScan();
                Navigator.pop(context);
              },
              child: const Text("Kapat"),
            ),
          ],
        ),
      ),
    );
  }
}
