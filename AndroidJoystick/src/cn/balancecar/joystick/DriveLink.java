package cn.balancecar.joystick;

interface DriveLink {
    interface Listener {
        void connected(DriveLink link);
        void ended(DriveLink link, String error);
    }

    void start();
    void move(int speed, int turn, boolean sendNow);
    void stop();
    void abort();
}
