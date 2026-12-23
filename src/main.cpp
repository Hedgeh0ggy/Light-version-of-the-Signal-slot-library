#include <signalslot.hpp>

#include <iostream>

void simpleTest()
{
    std::cout << "Simple Test\n";

    Signal<int> sig;

    sig.connect([] (int a) {
        std::cout << "value = " << a;
    });

    sig.emit(2);
    sig.disconnectAll();
    sig.emit(3);

    std::cout << std::endl << std::endl;
}

void classTest()
{
    std::cout << "Class Test\n";

    class A
    {
    public:
        void testA() { std::cout << "A class\n"; }
    };

    class B
    {
    public:
        void testB() { std::cout << "B class\n"; }
    };

    Signal<> sig;

    sig.connect([] () {
        std::cout << "Lyambda\n";
    });

    A a;
    B b1, b2;

    sig.connect(&a, &A::testA);
    sig.connect(&b1, &B::testB);
    sig.connect(&b2, &B::testB);

    sig.emit();

    sig.disconnect(1);
    std::cout << std::endl;
    sig.emit();

    sig.disconnect(2);
    std::cout << std::endl;
    sig.emit();

    sig.disconnectAll();
    std::cout << std::endl;
    sig.emit();

    std::cout << std::endl;
}

int main()
{
    simpleTest();
    classTest();

    return 0;
}