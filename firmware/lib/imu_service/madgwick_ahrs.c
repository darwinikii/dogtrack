#include "madgwick_ahrs.h"
#include <math.h>

static float inv_sqrt(float x) {
    float halfx = 0.5f * x;
    float y = x;
    long i = *(long*)&y;
    i = 0x5f3759df - (i >> 1);
    y = *(float*)&i;
    y = y * (1.5f - (halfx * y * y));
    y = y * (1.5f - (halfx * y * y));
    return y;
}

static void compute_angles(madgwick_handle_t *handle) {
    handle->roll = atan2f(handle->q0 * handle->q1 + handle->q2 * handle->q3, 0.5f - handle->q1 * handle->q1 - handle->q2 * handle->q2);
    float sinp = -2.0f * (handle->q1 * handle->q3 - handle->q0 * handle->q2);
    if (sinp > 1.0f) sinp = 1.0f;
    if (sinp < -1.0f) sinp = -1.0f;
    handle->pitch = asinf(sinp);
    handle->yaw = atan2f(handle->q1 * handle->q2 + handle->q0 * handle->q3, 0.5f - handle->q2 * handle->q2 - handle->q3 * handle->q3);
    handle->anglesComputed = true;
}

void madgwick_init(madgwick_handle_t *handle, float sampleFrequency, float beta) {
    handle->beta = beta;
    handle->q0 = 1.0f;
    handle->q1 = 0.0f;
    handle->q2 = 0.0f;
    handle->q3 = 0.0f;
    handle->invSampleFreq = 1.0f / sampleFrequency;
    handle->anglesComputed = false;
}

void madgwick_update(madgwick_handle_t *handle, float gx, float gy, float gz, float ax, float ay, float az, float mx, float my, float mz) {
    float recipNorm;
    float s0, s1, s2, s3;
    float qDot1, qDot2, qDot3, qDot4;
    float hx, hy;
    float _2q0mx, _2q0my, _2q0mz, _2q1mx, _2bx, _2bz, _4bx, _4bz, _2q0, _2q1, _2q2, _2q3, _2q0q2, _2q2q3, q0q0, q0q1, q0q2, q0q3, q1q1, q1q2, q1q3, q2q2, q2q3, q3q3;

    if ((mx == 0.0f) && (my == 0.0f) && (mz == 0.0f)) {
        madgwick_update_imu(handle, gx, gy, gz, ax, ay, az);
        return;
    }

    gx *= 0.0174533f;
    gy *= 0.0174533f;
    gz *= 0.0174533f;

    qDot1 = 0.5f * (-handle->q1 * gx - handle->q2 * gy - handle->q3 * gz);
    qDot2 = 0.5f * (handle->q0 * gx + handle->q2 * gz - handle->q3 * gy);
    qDot3 = 0.5f * (handle->q0 * gy - handle->q1 * gz + handle->q3 * gx);
    qDot4 = 0.5f * (handle->q0 * gz + handle->q1 * gy - handle->q2 * gx);

    if (!((ax == 0.0f) && (ay == 0.0f) && (az == 0.0f))) {
        recipNorm = inv_sqrt(ax * ax + ay * ay + az * az);
        ax *= recipNorm; ay *= recipNorm; az *= recipNorm;

        recipNorm = inv_sqrt(mx * mx + my * my + mz * mz);
        mx *= recipNorm; my *= recipNorm; mz *= recipNorm;

        _2q0mx = 2.0f * handle->q0 * mx;
        _2q0my = 2.0f * handle->q0 * my;
        _2q0mz = 2.0f * handle->q0 * mz;
        _2q1mx = 2.0f * handle->q1 * mx;
        _2q0 = 2.0f * handle->q0;
        _2q1 = 2.0f * handle->q1;
        _2q2 = 2.0f * handle->q2;
        _2q3 = 2.0f * handle->q3;
        _2q0q2 = 2.0f * handle->q0 * handle->q2;
        _2q2q3 = 2.0f * handle->q2 * handle->q3;
        q0q0 = handle->q0 * handle->q0;
        q0q1 = handle->q0 * handle->q1;
        q0q2 = handle->q0 * handle->q2;
        q0q3 = handle->q0 * handle->q3;
        q1q1 = handle->q1 * handle->q1;
        q1q2 = handle->q1 * handle->q2;
        q1q3 = handle->q1 * handle->q3;
        q2q2 = handle->q2 * handle->q2;
        q2q3 = handle->q2 * handle->q3;
        q3q3 = handle->q3 * handle->q3;

        hx = mx * q0q0 - _2q0my * handle->q3 + _2q0mz * handle->q2 + mx * q1q1 + _2q1 * my * handle->q2 + _2q1 * mz * handle->q3 - mx * q2q2 - mx * q3q3;
        hy = _2q0mx * handle->q3 + my * q0q0 - _2q0mz * handle->q1 + _2q1mx * handle->q2 - my * q1q1 + my * q2q2 + _2q2 * mz * handle->q3 - my * q3q3;
        _2bx = sqrtf(hx * hx + hy * hy);
        _2bz = -_2q0mx * handle->q2 + _2q0my * handle->q1 + mz * q0q0 + _2q1mx * handle->q3 - mz * q1q1 + _2q2 * my * handle->q3 - mz * q2q2 + mz * q3q3;
        _4bx = 2.0f * _2bx;
        _4bz = 2.0f * _2bz;

        s0 = -_2q2 * (2.0f * q1q3 - _2q0q2 - ax) + _2q1 * (2.0f * q0q1 + _2q2q3 - ay) - _2bz * handle->q2 * (_2bx * (0.5f - q2q2 - q3q3) + _2bz * (q1q3 - _2q0q2) - mx) + (-_2bx * handle->q3 + _2bz * handle->q1) * (_2bx * (q1q2 - q0q3) + _2bz * (q0q1 + q2q3) - my) + _2bx * handle->q2 * (_2bx * (q0q2 + q1q3) + _2bz * (0.5f - q1q1 - q2q2) - mz);
        s1 = _2q3 * (2.0f * q1q3 - _2q0q2 - ax) + _2q0 * (2.0f * q0q1 + _2q2q3 - ay) - 4.0f * handle->q1 * (1 - 2.0f * q1q1 - 2.0f * q2q2 - az) + _2bz * handle->q3 * (_2bx * (0.5f - q2q2 - q3q3) + _2bz * (q1q3 - _2q0q2) - mx) + (_2bx * handle->q2 + _2bz * handle->q0) * (_2bx * (q1q2 - q0q3) + _2bz * (q0q1 + q2q3) - my) + (_2bx * handle->q3 - _4bz * handle->q1) * (_2bx * (q0q2 + q1q3) + _2bz * (0.5f - q1q1 - q2q2) - mz);
        s2 = -_2q0 * (2.0f * q1q3 - _2q0q2 - ax) + _2q3 * (2.0f * q0q1 + _2q2q3 - ay) - 4.0f * handle->q2 * (1 - 2.0f * q1q1 - 2.0f * q2q2 - az) + (-_4bx * handle->q2 - _2bz * handle->q0) * (_2bx * (0.5f - q2q2 - q3q3) + _2bz * (q1q3 - _2q0q2) - mx) + (_2bx * handle->q1 + _2bz * handle->q3) * (_2bx * (q1q2 - q0q3) + _2bz * (q0q1 + q2q3) - my) + (_2bx * handle->q0 - _4bz * handle->q2) * (_2bx * (q0q2 + q1q3) + _2bz * (0.5f - q1q1 - q2q2) - mz);
        s3 = _2q1 * (2.0f * q1q3 - _2q0q2 - ax) + _2q2 * (2.0f * q0q1 + _2q2q3 - ay) + (-_4bx * handle->q3 + _2bz * handle->q1) * (_2bx * (0.5f - q2q2 - q3q3) + _2bz * (q1q3 - _2q0q2) - mx) + (-_2bx * handle->q0 + _2bz * handle->q2) * (_2bx * (q1q2 - q0q3) + _2bz * (q0q1 + q2q3) - my) + _2bx * handle->q1 * (_2bx * (q0q2 + q1q3) + _2bz * (0.5f - q1q1 - q2q2) - mz);
        recipNorm = inv_sqrt(s0 * s0 + s1 * s1 + s2 * s2 + s3 * s3);
        s0 *= recipNorm; s1 *= recipNorm; s2 *= recipNorm; s3 *= recipNorm;

        qDot1 -= handle->beta * s0;
        qDot2 -= handle->beta * s1;
        qDot3 -= handle->beta * s2;
        qDot4 -= handle->beta * s3;
    }

    handle->q0 += qDot1 * handle->invSampleFreq;
    handle->q1 += qDot2 * handle->invSampleFreq;
    handle->q2 += qDot3 * handle->invSampleFreq;
    handle->q3 += qDot4 * handle->invSampleFreq;

    recipNorm = inv_sqrt(handle->q0 * handle->q0 + handle->q1 * handle->q1 + handle->q2 * handle->q2 + handle->q3 * handle->q3);
    handle->q0 *= recipNorm; handle->q1 *= recipNorm; handle->q2 *= recipNorm; handle->q3 *= recipNorm;
    handle->anglesComputed = false;
}

void madgwick_update_imu(madgwick_handle_t *handle, float gx, float gy, float gz, float ax, float ay, float az) {
    float recipNorm;
    float s0, s1, s2, s3;
    float qDot1, qDot2, qDot3, qDot4;
    float _2q0, _2q1, _2q2, _2q3, _4q0, _4q1, _4q2, _8q1, _8q2, q0q0, q1q1, q2q2, q3q3;

    gx *= 0.0174533f; gy *= 0.0174533f; gz *= 0.0174533f;

    qDot1 = 0.5f * (-handle->q1 * gx - handle->q2 * gy - handle->q3 * gz);
    qDot2 = 0.5f * (handle->q0 * gx + handle->q2 * gz - handle->q3 * gy);
    qDot3 = 0.5f * (handle->q0 * gy - handle->q1 * gz + handle->q3 * gx);
    qDot4 = 0.5f * (handle->q0 * gz + handle->q1 * gy - handle->q2 * gx);

    if (!((ax == 0.0f) && (ay == 0.0f) && (az == 0.0f))) {
        recipNorm = inv_sqrt(ax * ax + ay * ay + az * az);
        ax *= recipNorm; ay *= recipNorm; az *= recipNorm;

        _2q0 = 2.0f * handle->q0; _2q1 = 2.0f * handle->q1; _2q2 = 2.0f * handle->q2; _2q3 = 2.0f * handle->q3;
        _4q0 = 4.0f * handle->q0; _4q1 = 4.0f * handle->q1; _4q2 = 4.0f * handle->q2;
        _8q1 = 8.0f * handle->q1; _8q2 = 8.0f * handle->q2;
        q0q0 = handle->q0 * handle->q0; q1q1 = handle->q1 * handle->q1; q2q2 = handle->q2 * handle->q2; q3q3 = handle->q3 * handle->q3;

        s0 = _4q0 * q2q2 + _2q2 * ax + _4q0 * q1q1 - _2q1 * ay;
        s1 = _4q1 * q3q3 - _2q3 * ax + 4.0f * q0q0 * handle->q1 - _2q0 * ay - _4q1 + _8q1 * q1q1 + _8q1 * q2q2 + _4q1 * az;
        s2 = 4.0f * q0q0 * handle->q2 + _2q0 * ax + _4q2 * q3q3 - _2q3 * ay - _4q2 + _8q2 * q1q1 + _8q2 * q2q2 + _4q2 * az;
        s3 = 4.0f * q1q1 * handle->q3 - _2q1 * ax + 4.0f * q2q2 * handle->q3 - _2q2 * ay;
        recipNorm = inv_sqrt(s0 * s0 + s1 * s1 + s2 * s2 + s3 * s3);
        s0 *= recipNorm; s1 *= recipNorm; s2 *= recipNorm; s3 *= recipNorm;

        qDot1 -= handle->beta * s0;
        qDot2 -= handle->beta * s1;
        qDot3 -= handle->beta * s2;
        qDot4 -= handle->beta * s3;
    }

    handle->q0 += qDot1 * handle->invSampleFreq;
    handle->q1 += qDot2 * handle->invSampleFreq;
    handle->q2 += qDot3 * handle->invSampleFreq;
    handle->q3 += qDot4 * handle->invSampleFreq;

    recipNorm = inv_sqrt(handle->q0 * handle->q0 + handle->q1 * handle->q1 + handle->q2 * handle->q2 + handle->q3 * handle->q3);
    handle->q0 *= recipNorm; handle->q1 *= recipNorm; handle->q2 *= recipNorm; handle->q3 *= recipNorm;
    handle->anglesComputed = false;
}

float madgwick_get_roll(madgwick_handle_t *handle) {
    if (!handle->anglesComputed) compute_angles(handle);
    return handle->roll * 57.29578f;
}

float madgwick_get_pitch(madgwick_handle_t *handle) {
    if (!handle->anglesComputed) compute_angles(handle);
    return handle->pitch * 57.29578f;
}

float madgwick_get_yaw(madgwick_handle_t *handle) {
    if (!handle->anglesComputed) compute_angles(handle);
    float yaw = -handle->yaw * 57.29578f + 180.0f;
    if (yaw >= 360.0f) yaw -= 360.0f;
    if (yaw < 0.0f) yaw += 360.0f;
    return yaw;
}

void madgwick_set_delta_t(madgwick_handle_t *handle, float deltaT) {
    handle->invSampleFreq = deltaT;
}

void madgwick_set_beta(madgwick_handle_t *handle, float beta) {
    handle->beta = beta;
}
