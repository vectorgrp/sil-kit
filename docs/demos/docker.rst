.. include:: /substitutions.rst
.. include:: ./abstracts.rst

.. _sec:docker-demo:

===================
Demos in Containers
===================

|DemoAbstractDocker|

.. contents::
    :depth: 1
    :local:

Overview
~~~~~~~~

The sample runs the communication demos with Docker Compose, in one simulation: the :ref:`Can<sec:can-demo>`, :ref:`Ethernet<sec:eth-demo>`, :ref:`Lin<sec:lin-demo>`, :ref:`PubSub<sec:pubsub-demo>` and :ref:`Rpc<sec:rpc-demo>` demos, a registry and a system controller, each in its own container.
The :ref:`FlexRay demo<sec:flexray-demo>` is left out, as it needs the |ProductName| Network Simulator.
The demo participants are coordinated and use virtual time synchronization.
All containers run the same image, which holds the |ProductName| library, the utilities and the demos.
The container's command selects the role.

Files
    * :repo-link:`Dockerfile <Demos/docker/Dockerfile>`: the image, with |ProductName| from a release package, built from the sources, or from a package you have
    * :repo-link:`compose.yaml <Demos/docker/compose.yaml>`: the simulation
Requirements
    * Docker Engine 25 or newer with Docker Compose, or Docker Desktop
    * For the release package: a ``linux/amd64`` host.
      On ``arm64``, :ref:`build from the sources<sec:docker-demo-source>`.

Run the demo
~~~~~~~~~~~~

In the ``Demos`` folder of a clone of the repository, or in the ``SilKit-Demos`` folder of a release package:

.. code-block:: console

    cd docker
    docker compose up --build

Compose builds the image, starts the registry, and starts the other containers once the registry accepts connections.
The system controller starts the simulation as soon as every demo participant has joined:

.. code-block:: console

    can-reader-1  | [...] [CanReader] [info] [User] --------- Simulation step T=0ms ---------
    can-reader-1  | [...] [CanReader] [info] [User] Receive CAN FD frame: canId=3, data='CAN 1'

To follow one demo, open another terminal and name its services, e.g., ``docker compose logs -f lin-master lin-slave``.
The dynamic Lin demos join as ``LinMasterDynamic`` and ``LinSlaveDynamic`` on the network ``LIN2``, apart from the Lin demos.

To stop, press :kbd:`Ctrl+C` or run ``docker compose down``.
The system controller ends the simulation, and every container exits.

What makes it work
~~~~~~~~~~~~~~~~~~

* The registry listens on all interfaces: ``--listen-uri silkit://0.0.0.0:8500``.
  With its default, ``localhost``, it accepts connections from its own container only.
* The participants connect to the registry by its service name: ``--registry-uri silkit://registry:8500`` for the demos, ``--connect-uri silkit://registry:8500`` for the utilities.
  Compose puts all services on one network, on which the service names resolve to the containers' addresses.
* The participants find each other through the registry, which tells each participant the addresses of the others.
  No further ports need to be configured or published.
* The participants start only after the registry accepts connections: the registry has a health check, and the participants depend on it being healthy.
* The image runs ``tini`` as the first process, which forwards ``SIGTERM`` to the participant, so it stops cleanly.

Add participants
~~~~~~~~~~~~~~~~

Containers started with ``docker run`` join the simulation through the Compose network, ``sil-kit-demos_default``.
The image is ``sil-kit-demos:release``, or ``sil-kit-demos:source`` when :ref:`built from the sources<sec:docker-demo-source>`, or ``sil-kit-demos:package`` when built from a package.
For example, the :ref:`sil-kit-monitor<sec:util-monitor>`, which shows the participants' states:

.. code-block:: console

    docker run --rm -it --network sil-kit-demos_default sil-kit-demos:release \
        sil-kit-monitor --connect-uri silkit://registry:8500

Or a second ``CanReader`` that joins the running simulation, without virtual time synchronization:

.. code-block:: console

    docker run --rm -it --network sil-kit-demos_default sil-kit-demos:release \
        SilKitDemoCanReader --name CanReader2 --registry-uri silkit://registry:8500 --async --autonomous

.. _sec:docker-demo-source:

Build from the sources
~~~~~~~~~~~~~~~~~~~~~~

The ``source`` target of the Dockerfile builds |ProductName| from the repository instead of downloading a release package.
Use it for unreleased changes, and on ``arm64``, for which there are no release packages.
It needs a clone of the repository with its submodules, which Compose passes to the build as the ``silkit-source`` context:

.. code-block:: console

    git submodule update --init --recursive
    cd Demos/docker
    SILKIT_FROM=source docker compose up --build

In PowerShell, set the variable with ``$env:SILKIT_FROM="source"`` first.
The build directory is kept in a build cache, so a rebuild compiles only what changed.

The Dockerfile's ``build`` stage holds the toolchain and the |ProductName| headers and CMake package in ``/opt/silkit``.
To compile your own participants against it, build the stage from the repository root and start your image ``FROM sil-kit-build``, with ``-DCMAKE_PREFIX_PATH=/opt/silkit``:

.. code-block:: console

    docker build --target build --build-context silkit-source=. -t sil-kit-build Demos/docker

Use a package you have
~~~~~~~~~~~~~~~~~~~~~~

The ``package`` target takes |ProductName| from an unpacked Linux package instead, e.g., one built by CI.
Pass the folder that holds ``bin`` and ``lib``, which is the ``SilKit`` folder in a release package:

.. code-block:: console

    SILKIT_FROM=package SILKIT_PACKAGE=<folder> docker compose up --build

The pull request CI runs the demos this way, with the package of its Linux build.

Use another release
~~~~~~~~~~~~~~~~~~~

The Dockerfile names the release in ``SILKIT_VERSION`` and the SHA-256 of its Ubuntu 24.04 package in ``SILKIT_SHA256``.
To use another release, take the checksum of ``SilKit-<version>-ubuntu-24.04-x86_64-gcc.zip`` from the release's ``SHA256`` file:

.. code-block:: console

    docker compose build --build-arg SILKIT_VERSION=<version> --build-arg SILKIT_SHA256=<checksum>
    docker compose up
