import 'package:flutter_test/flutter_test.dart';
import 'package:esp32_dogtrack_ui/main.dart';
import 'package:provider/provider.dart';
import 'package:esp32_dogtrack_ui/controllers/bluetooth_controller.dart';
import 'package:esp32_dogtrack_ui/controllers/location_controller.dart';

void main() {
  testWidgets('App loads smoke test', (WidgetTester tester) async {
    // Build our app and trigger a frame.
    await tester.pumpWidget(
      MultiProvider(
        providers: [
          ChangeNotifierProvider(create: (_) => BluetoothController()),
          ChangeNotifierProvider(create: (_) => LocationController()),
        ],
        child: const MyApp(),
      ),
    );

    // Verify that the main UI is present.
    expect(find.text('Verileri Gör'), findsOneWidget);
  });
}
