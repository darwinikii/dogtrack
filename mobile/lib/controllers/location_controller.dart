import 'dart:async';
import 'package:flutter/material.dart';
import 'package:geolocator/geolocator.dart';
import 'package:latlong2/latlong.dart';
import '../services/compass_service.dart';

class LocationController extends ChangeNotifier {
  LatLng? _userPosition;
  LatLng? get userPosition => _userPosition;

  double? _heading;
  double? get heading => _heading;

  StreamSubscription<Position>? _posSub;
  StreamSubscription<double?>? _compSub;

  LocationController() {
    _userPosition = const LatLng(39.9334, 32.8597);
    _init();
  }

  Future<void> _init() async {
    bool serviceEnabled = await Geolocator.isLocationServiceEnabled();
    if (!serviceEnabled) return;

    LocationPermission permission = await Geolocator.checkPermission();
    if (permission == LocationPermission.denied) {
      permission = await Geolocator.requestPermission();
      if (permission == LocationPermission.denied) return;
    }

    _posSub = Geolocator.getPositionStream(
      locationSettings: const LocationSettings(
        accuracy: LocationAccuracy.high,
        distanceFilter: 1,
      ),
    ).listen((Position position) {
      _userPosition = LatLng(position.latitude, position.longitude);
      notifyListeners();
    });

    _compSub = CompassService.instance.headingStream.listen((double? heading) {
      _heading = heading;
      notifyListeners();
    });
  }

  @override
  void dispose() {
    _posSub?.cancel();
    _compSub?.cancel();
    super.dispose();
  }
}
